#include "Timer.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace gfw
{
    Timer::Timer()
    {
        LARGE_INTEGER freq{};
        QueryPerformanceFrequency(&freq);
        m_secondsPerCount = 1.0 / static_cast<double>(freq.QuadPart);
        Reset();
    }

    void Timer::Reset()
    {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        m_baseTime = now.QuadPart;
        m_prevTime = now.QuadPart;
        m_currTime = now.QuadPart;
        m_deltaTime = 0.0;
        m_totalTime = 0.0;
    }

    void Timer::Tick()
    {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        m_currTime = now.QuadPart;

        m_deltaTime = static_cast<double>(m_currTime - m_prevTime) * m_secondsPerCount;
        if (m_deltaTime < 0.0)
        {
            m_deltaTime = 0.0;
        }

        m_prevTime = m_currTime;
        m_totalTime = static_cast<double>(m_currTime - m_baseTime) * m_secondsPerCount;
    }
}

