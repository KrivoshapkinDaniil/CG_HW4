#pragma once

#include <cstdint>

namespace gfw
{
    class Timer
    {
    public:
        Timer();

        void Reset();
        void Tick();

        float DeltaTime() const { return static_cast<float>(m_deltaTime); }
        float TotalTime() const { return static_cast<float>(m_totalTime); }

    private:
        double m_secondsPerCount = 0.0;
        double m_deltaTime = 0.0;
        double m_totalTime = 0.0;

        int64_t m_baseTime = 0;
        int64_t m_prevTime = 0;
        int64_t m_currTime = 0;
    };
}

