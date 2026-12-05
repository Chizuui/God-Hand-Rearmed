#pragma once

#include <cstdint>
#include <cstring>

// The views' base (claude/native-60-plan.md decision 4): a guest record seen through a native's env, so a readable
// native reads and writes game memory under the decomp's names (the generated views beside this file) and still runs
// in the shadow harness (RealEnv: the RAM; ShadowEnv: the scratch, each first touch recorded). A record's base is its
// RAM offset (native_function.h plainRam), not the guest address.
namespace kamite::game::view
{
    // One field: reads and writes go to the env at once (no caching), as the game's own loads and stores do.
    template <class Env, class T>
    struct Field
    {
        Env &env;
        uint32_t at;
        operator T() const
        {
            T v;
            std::memcpy(&v, env.at(at, sizeof(T)), sizeof(T));
            return v;
        }
        const Field &operator=(T v) const
        {
            std::memcpy(env.at(at, sizeof(T)), &v, sizeof(T));
            return *this;
        }
        const Field &operator=(const Field &other) const { return *this = static_cast<T>(other); }
        const Field &operator+=(T d) const { return *this = static_cast<T>(static_cast<T>(*this) + d); }
        const Field &operator-=(T d) const { return *this = static_cast<T>(static_cast<T>(*this) - d); }
    };

    template <class Env, class T, uint32_t N>
    struct Array
    {
        Env &env;
        uint32_t at;
        Field<Env, T> operator[](uint32_t i) const { return {env, at + i * static_cast<uint32_t>(sizeof(T))}; }
    };

    template <class Env>
    struct Record
    {
        Record(Env &env, uint32_t base) : m_env(env), m_base(base) {}
        Env &env() const { return m_env; }
        uint32_t base() const { return m_base; }
        template <class T>
        Field<Env, T> field(uint32_t offset) const { return {m_env, m_base + offset}; }
        template <class T, uint32_t N>
        Array<Env, T, N> array(uint32_t offset) const { return {m_env, m_base + offset}; }

    private:
        Env &m_env;
        uint32_t m_base;
    };

    // A field the decomp has not named (an unkNNN span, or a class with no header): read raw, the native's comment says
    // what it is (decision 4: the name goes upstream, the view follows at the next name import).
    template <class T, class R>
    auto raw(const R &record, uint32_t offset)
    {
        return record.template field<T>(offset);
    }
}
