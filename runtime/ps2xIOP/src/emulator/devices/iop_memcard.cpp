#include "iop_memcard.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <system_error>

#if defined(__ANDROID__)
#include <chrono>
#include <condition_variable>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <thread>
#include <unistd.h>
#endif

namespace ps2x::iop::detail
{
#if defined(__ANDROID__)
    // Android: the card lives in RAM and a thread of its own writes the changed pages back to the file. The game's card
    // I/O comes 128 bytes at a time (~1 500 writes for a save, hundreds of reads to open the save menu) on the EE's time,
    // since the IOP runs in step with it, and the card file sits on /sdcard, which is FUSE. An Infinix X6815D (MT6877,
    // Android 13) ran at 6 FPS while saving, players saw saves stop at 0 FPS, and a card the player killed in mid-save
    // came back corrupt (Dec 12). On a Redmi 13C (kernel 6.6) the same I/O took 7 ms a save, with no lag. Now the game's
    // reads and writes are memcpy; the thread writes the changed pages in contiguous runs while the game goes on, so the
    // file trails RAM by the time those writes take, not by seconds of play. "[SIO2] memory card ...: saved" logs each burst.
    struct VirtualMemoryCard::RamImage
    {
        std::vector<uint8_t> bytes;
        std::vector<uint8_t> dirty = std::vector<uint8_t>(kPageCount, uint8_t{0u}); // per raw page
        std::mutex mutex;
        std::condition_variable wake;
        bool pending = false;
        bool stop = false;
        uint64_t gameWrites = 0u; // the game's card writes since the last burst was logged
        int fd = -1;
        std::string name;
        std::thread thread;

        ~RamImage()
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                stop = true;
            }
            wake.notify_one();
            if (thread.joinable())
                thread.join(); // writes what is still pending first
            if (fd >= 0)
                ::close(fd);
        }

        void write(uint64_t address, const uint8_t *source, size_t size)
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                std::copy_n(source, size, bytes.begin() + static_cast<std::ptrdiff_t>(address));
                const uint64_t last = std::min<uint64_t>((address + size - 1u) / kRawPageSize, kPageCount - 1u);
                for (uint64_t page = address / kRawPageSize; page <= last; ++page)
                    dirty[page] = 1u;
                ++gameWrites;
                pending = true;
            }
            wake.notify_one();
        }

        void run()
        {
            std::vector<uint8_t> copy;
            std::vector<std::pair<uint64_t, uint64_t>> runs; // file offset, bytes
            uint64_t burstBytes = 0u, burstWrites = 0u, burstGameWrites = 0u, ioErrors = 0u;
            double burstMs = 0.0;
            const auto logBurst = [&]
            {
                std::fprintf(stderr, "[SIO2] memory card %s: saved (%llu card writes, %llu KB to the file in %llu writes, %.1f ms, in the background)\n",
                             name.c_str(), static_cast<unsigned long long>(burstGameWrites),
                             static_cast<unsigned long long>(burstBytes / 1024u), static_cast<unsigned long long>(burstWrites), burstMs);
                burstBytes = burstWrites = burstGameWrites = 0u;
                burstMs = 0.0;
            };
            std::unique_lock<std::mutex> lock(mutex);
            for (;;)
            {
                if (!pending)
                {
                    if (stop)
                        break;
                    // A burst is over once no write came for a second: log it then.
                    if (burstWrites != 0u && !wake.wait_for(lock, std::chrono::seconds(1), [this] { return pending || stop; }))
                        logBurst();
                    else if (burstWrites == 0u)
                        wake.wait(lock, [this] { return pending || stop; });
                    continue;
                }
                // Gather for 100 ms first: a save is ~5 700 card writes (Redmi 13C, Dec 12), 1 476 file writes when
                // taken as they came; a slow /sdcard pays for each one.
                wake.wait_for(lock, std::chrono::milliseconds(100), [this] { return stop; });
                pending = false;
                burstGameWrites += gameWrites;
                gameWrites = 0u;
                runs.clear();
                copy.clear();
                for (uint64_t page = 0u; page < kPageCount;)
                {
                    if (dirty[page] == 0u)
                    {
                        ++page;
                        continue;
                    }
                    const uint64_t first = page;
                    while (page < kPageCount && dirty[page] != 0u)
                        dirty[page++] = 0u;
                    runs.emplace_back(first * kRawPageSize, (page - first) * kRawPageSize);
                    copy.insert(copy.end(), bytes.begin() + static_cast<std::ptrdiff_t>(first * kRawPageSize),
                                bytes.begin() + static_cast<std::ptrdiff_t>(page * kRawPageSize));
                }
                lock.unlock();
                const auto start = std::chrono::steady_clock::now();
                const uint8_t *from = copy.data();
                for (const auto &[offset, size] : runs)
                {
                    for (uint64_t done = 0u; done < size;)
                    {
                        const ssize_t wrote = ::pwrite(fd, from + done, size - done, static_cast<off_t>(offset + done));
                        if (wrote <= 0)
                        {
                            if (ioErrors++ < 8u)
                                std::fprintf(stderr, "[SIO2] ERROR: memory card %s: host write of %llu bytes at 0x%llx failed\n",
                                             name.c_str(), static_cast<unsigned long long>(size - done),
                                             static_cast<unsigned long long>(offset + done));
                            break;
                        }
                        done += static_cast<uint64_t>(wrote);
                    }
                    from += size;
                    ++burstWrites;
                    burstBytes += size;
                }
                burstMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                lock.lock();
            }
            if (burstWrites != 0u)
                logBurst();
        }
    };
#endif

    namespace
    {
        constexpr uint8_t kDeviceMemoryCard = 0x81u;
        constexpr uint8_t kAck = 0x2Bu;

        constexpr uint8_t kProbe = 0x11u;
        constexpr uint8_t kWriteDeleteEnd = 0x12u;
        constexpr uint8_t kSetEraseSector = 0x21u;
        constexpr uint8_t kSetWriteSector = 0x22u;
        constexpr uint8_t kSetReadSector = 0x23u;
        constexpr uint8_t kGetSpecs = 0x26u;
        constexpr uint8_t kSetTerminator = 0x27u;
        constexpr uint8_t kGetTerminator = 0x28u;
        constexpr uint8_t kWriteData = 0x42u;
        constexpr uint8_t kReadData = 0x43u;
        constexpr uint8_t kReadWriteEnd = 0x81u;
        constexpr uint8_t kEraseBlock = 0x82u;
        constexpr uint8_t kBoot = 0xBFu;
        constexpr uint8_t kAuthXor = 0xF0u;
        constexpr uint8_t kAuthReset = 0xF3u;
        constexpr uint8_t kAuthF7 = 0xF7u;
    }

    void VirtualMemoryCard::attach(std::filesystem::path path, bool createIfMissing)
    {
        if (m_file.is_open())
            m_file.close();
#if defined(__ANDROID__)
        m_ram.reset(); // the old file gets what is still pending first
#endif
        m_path = std::move(path);
        m_create = createIfMissing;
        m_opened = false;
        m_available = false;
    }

    void VirtualMemoryCard::reset()
    {
        m_terminator = kTerminatorReady;
        m_transferAddress = 0u;
    }

    bool VirtualMemoryCard::present()
    {
        if (!m_opened)
        {
            m_available = open();
            // Log only (sweep L7): an existing card file that cannot be used looked like an empty slot with no word.
            std::error_code error;
            if (!m_available && !m_path.empty() && std::filesystem::exists(m_path, error))
                std::fprintf(stderr, "[SIO2] ERROR: memory card %s exists but cannot be used (size %llu, need %llu, or locked): slot empty\n",
                             m_path.string().c_str(),
                             static_cast<unsigned long long>(std::filesystem::file_size(m_path, error)),
                             static_cast<unsigned long long>(kImageSize));
        }
        return m_available;
    }

    bool VirtualMemoryCard::open()
    {
        m_opened = true;
        if (m_path.empty())
            return false;
        std::error_code error;
        const bool exists = std::filesystem::exists(m_path, error);
        if (!exists)
        {
            if (!m_create)
                return false;
            if (m_path.has_parent_path())
                std::filesystem::create_directories(m_path.parent_path(), error);
            std::ofstream created(m_path, std::ios::binary | std::ios::trunc);
            const std::vector<uint8_t> blank(uint64_t{kRawPageSize} * kPagesPerBlock * 64u, uint8_t{0xFFu});
            for (uint64_t written = 0; written < kImageSize; written += blank.size())
                created.write(reinterpret_cast<const char *>(blank.data()), static_cast<std::streamsize>(blank.size()));
            if (!created)
                return false;
        }
        else if (std::filesystem::file_size(m_path, error) != kImageSize)
        {
            return false;
        }
#if defined(__ANDROID__)
        const auto start = std::chrono::steady_clock::now();
        auto ram = std::make_shared<RamImage>();
        ram->name = m_path.filename().string();
        ram->bytes.resize(kImageSize);
        std::ifstream in(m_path, std::ios::binary);
        in.read(reinterpret_cast<char *>(ram->bytes.data()), static_cast<std::streamsize>(kImageSize));
        ram->fd = ::open(m_path.c_str(), O_RDWR | O_CLOEXEC);
        if (!in || ram->fd < 0)
            return false;
        ram->thread = std::thread([r = ram.get()] { r->run(); });
        m_ram = std::move(ram);
        std::fprintf(stderr, "[SIO2] memory card %s: in RAM (read in %.1f ms), written back to the file in the background\n",
                     m_ram->name.c_str(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        return true;
#else
        m_file.open(m_path, std::ios::binary | std::ios::in | std::ios::out);
        return m_file.is_open();
#endif
    }

    void VirtualMemoryCard::read(uint64_t address, uint8_t *destination, size_t size)
    {
        std::fill_n(destination, size, uint8_t{0xFFu});
        if (address >= kImageSize)
            return;
        const size_t available = static_cast<size_t>(std::min<uint64_t>(size, kImageSize - address));
#if defined(__ANDROID__)
        // Only this (the IOP's) thread changes the bytes; the writer thread only reads them.
        std::copy_n(m_ram->bytes.begin() + static_cast<std::ptrdiff_t>(address), available, destination);
        return;
#endif
        m_file.clear();
        m_file.seekg(static_cast<std::streamoff>(address));
        m_file.read(reinterpret_cast<char *>(destination), static_cast<std::streamsize>(available));
    }

    void VirtualMemoryCard::write(uint64_t address, const uint8_t *source, size_t size)
    {
        if (address >= kImageSize)
            return;
        const size_t available = static_cast<size_t>(std::min<uint64_t>(size, kImageSize - address));
#if defined(__ANDROID__)
        if (available != 0u)
            m_ram->write(address, source, available);
        return;
#endif
        m_file.clear();
        m_file.seekp(static_cast<std::streamoff>(address));
        m_file.write(reinterpret_cast<const char *>(source), static_cast<std::streamsize>(available));
        m_file.flush();
        // Log only (sweep L7): the game still gets its ACK, as before, but a failed host write is no longer silent.
        if (!m_file && m_ioErrors < 8u)
        {
            ++m_ioErrors;
            std::fprintf(stderr, "[SIO2] ERROR: memory card %s: host write of %zu bytes at 0x%llx failed\n",
                         m_path.string().c_str(), available, static_cast<unsigned long long>(address));
        }
    }

    void VirtualMemoryCard::eraseBlock(uint64_t address)
    {
        const std::vector<uint8_t> blank(uint64_t{kRawPageSize} * kPagesPerBlock, uint8_t{0xFFu});
        write(address, blank.data(), blank.size());
    }

    size_t VirtualMemoryCard::transfer(const std::vector<uint8_t> &command, std::vector<uint8_t> &response)
    {
        if (command.size() < 2u || command[0] != kDeviceMemoryCard || !present())
            return 0u;
        if (m_absentProbes != 0u) // card pulled after a savestate load (see serialize): no response, like an empty slot
        {
            if (command[1] == kProbe && --m_absentProbes == 0u)
                std::fprintf(stderr, "[SIO2] memory card %s: back after a savestate load (MCMAN re-reads it)\n",
                             m_path.filename().string().c_str());
            return 0u;
        }

        size_t cursor = 2u;
        auto next = [&]() -> uint8_t
        { return cursor < command.size() ? command[cursor++] : uint8_t{0u}; };

        std::vector<uint8_t> out{0x00u, 0x00u};
        auto acknowledge = [&](size_t length)
        {
            while (out.size() + 2u < length)
                out.push_back(0x00u);
            out.push_back(kAck);
            out.push_back(m_terminator);
        };

        switch (command[1])
        {
        case kProbe:
        case kWriteDeleteEnd:
        case kReadWriteEnd:
            acknowledge(4u);
            break;
        case kSetEraseSector:
        case kSetWriteSector:
        case kSetReadSector:
        {
            std::array<uint8_t, 4> bytes{};
            for (uint8_t &byte : bytes)
                byte = next();
            (void)next();
            const uint32_t sector = bytes[0] | (bytes[1] << 8u) | (bytes[2] << 16u) | (static_cast<uint32_t>(bytes[3]) << 24u);
            m_transferAddress = uint64_t{kRawPageSize} * sector;
            acknowledge(9u);
            break;
        }
        case kGetSpecs:
        {
            const std::array<uint8_t, 8> specs{static_cast<uint8_t>(kPageSize), static_cast<uint8_t>(kPageSize >> 8u),
                                               static_cast<uint8_t>(kPagesPerBlock), static_cast<uint8_t>(kPagesPerBlock >> 8u),
                                               static_cast<uint8_t>(kPageCount), static_cast<uint8_t>(kPageCount >> 8u),
                                               static_cast<uint8_t>(kPageCount >> 16u), static_cast<uint8_t>(kPageCount >> 24u)};
            uint8_t checksum = 0u;
            out.push_back(kAck);
            for (const uint8_t byte : specs)
            {
                out.push_back(byte);
                checksum ^= byte;
            }
            out.push_back(checksum);
            out.push_back(m_terminator);
            break;
        }
        case kSetTerminator:
            m_terminator = next();
            out.push_back(0x00u);
            out.push_back(kAck);
            out.push_back(m_terminator);
            break;
        case kGetTerminator:
            out.push_back(kAck);
            out.push_back(m_terminator);
            out.push_back(m_terminator);
            break;
        case kWriteData:
        {
            const uint8_t length = next();
            std::vector<uint8_t> data(length);
            uint8_t checksum = 0u;
            for (uint8_t &byte : data)
            {
                byte = next();
                checksum ^= byte;
            }
            write(m_transferAddress, data.data(), data.size());
            m_transferAddress += length;
            out.push_back(0x00u);
            out.push_back(kAck);
            out.insert(out.end(), length, uint8_t{0x00u});
            out.push_back(checksum);
            out.push_back(m_terminator);
            break;
        }
        case kReadData:
        {
            const uint8_t length = next();
            std::vector<uint8_t> data(length);
            read(m_transferAddress, data.data(), data.size());
            m_transferAddress += length;
            uint8_t checksum = 0u;
            for (const uint8_t byte : data)
                checksum ^= byte;
            out.push_back(0x00u);
            out.push_back(kAck);
            out.insert(out.end(), data.begin(), data.end());
            out.push_back(checksum);
            out.push_back(m_terminator);
            break;
        }
        case kEraseBlock:
            eraseBlock(m_transferAddress);
            acknowledge(4u);
            break;
        case kBoot:
        case kAuthF7:
            acknowledge(5u);
            break;
        case kAuthReset:
            m_terminator = kTerminatorReady;
            acknowledge(5u);
            break;
        case kAuthXor:
        {
            const uint8_t mode = next();
            switch (mode)
            {
            case 0x01u:
            case 0x02u:
            case 0x04u:
            case 0x0Fu:
            case 0x11u:
            case 0x13u:
            {
                uint8_t checksum = 0u;
                for (int i = 0; i < 8; ++i)
                    checksum ^= next();
                out.push_back(0x00u);
                out.push_back(kAck);
                out.insert(out.end(), 8u, uint8_t{0x00u});
                out.push_back(checksum);
                out.push_back(m_terminator);
                break;
            }
            case 0x06u:
            case 0x07u:
            case 0x0Bu:
                acknowledge(14u);
                break;
            default:
                acknowledge(5u);
                break;
            }
            break;
        }
        default:
            return 0u;
        }

        std::copy_n(out.begin(), std::min(out.size(), response.size()), response.begin());
        return out.size();
    }
}
