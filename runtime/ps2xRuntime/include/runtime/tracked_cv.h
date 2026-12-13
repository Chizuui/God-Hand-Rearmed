#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>

namespace ps2x
{
    // A condition variable that skips its wake when nobody waits on it. Bionic's pthread_cond_signal and broadcast make
    // a futex syscall every time, waiter or not, and the VU1, GIF and GS hand-offs signal every job and chunk (Redmi 13C
    // profile, Dec 13: ~8% of the VU thread, a third of the GIF thread's time in futex calls). A waiter is counted under
    // the caller's mutex before it sleeps; a notifier changes the state under that same mutex and reads the count after,
    // so a waiter it skips had not looked at the state yet and sees the change itself. Every predicate's state must
    // change under the waiter's mutex (as all of asyncvif's and GSThreadedBackend's do). PS2X_CV_ALWAYS_NOTIFY=1: wakes
    // every time, as std::condition_variable.
    class TrackedCv
    {
    public:
        template <class Predicate>
        void wait(std::unique_lock<std::mutex> &lock, Predicate pred)
        {
            if (pred())
                return;
            m_waiters.fetch_add(1, std::memory_order_relaxed);
            m_cv.wait(lock, pred);
            m_waiters.fetch_sub(1, std::memory_order_relaxed);
        }

        template <class Rep, class Period, class Predicate>
        bool wait_for(std::unique_lock<std::mutex> &lock, const std::chrono::duration<Rep, Period> &timeout, Predicate pred)
        {
            if (pred())
                return true;
            m_waiters.fetch_add(1, std::memory_order_relaxed);
            const bool result = m_cv.wait_for(lock, timeout, pred);
            m_waiters.fetch_sub(1, std::memory_order_relaxed);
            return result;
        }

        template <class Clock, class Duration, class Predicate>
        bool wait_until(std::unique_lock<std::mutex> &lock, const std::chrono::time_point<Clock, Duration> &deadline, Predicate pred)
        {
            if (pred())
                return true;
            m_waiters.fetch_add(1, std::memory_order_relaxed);
            const bool result = m_cv.wait_until(lock, deadline, pred);
            m_waiters.fetch_sub(1, std::memory_order_relaxed);
            return result;
        }

        void notify_one()
        {
            if (always() || m_waiters.load(std::memory_order_relaxed) != 0)
                m_cv.notify_one();
        }

        void notify_all()
        {
            if (always() || m_waiters.load(std::memory_order_relaxed) != 0)
                m_cv.notify_all();
        }

    private:
        static bool always()
        {
            static const bool on = [] {
                const char *value = std::getenv("PS2X_CV_ALWAYS_NOTIFY");
                return value && *value == '1';
            }();
            return on;
        }

        std::condition_variable m_cv;
        std::atomic<int> m_waiters{0};
    };
}
