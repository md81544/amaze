#pragma once

#include <random>
#include <vector>

namespace marengo {
namespace amaze {
namespace utils {

double sine(double degrees);
double cosine(double degrees);
// The generator behind rnd(), randomly seeded unless seedRandom() is called,
// e.g. so a trace (see trace.h) comes out the same each time
std::mt19937& randomGenerator();
void seedRandom(unsigned int seed);
uint8_t rnd(uint8_t max); // return random integer from range [0-max)
template <typename T> T rnd(T max)
{
    if (max <= T(0)) {
        return T(0);
    }
    std::mt19937& gen = randomGenerator();
    if constexpr (std::is_floating_point_v<T>) {
        std::uniform_real_distribution<T> distrib(T(0), max);
        return distrib(gen);
    } else {
        if (max < T(2)) {
            return T(0);
        }
        std::uniform_int_distribution<T> distrib(T(0), max - T(1));
        return distrib(gen);
    }
}
template <typename T>
    requires std::integral<T> || std::floating_point<T>
int sgn(T x)
{
    if (x > 0.0) {
        return 1;
    }
    if (x < 0.0) {
        return -1;
    }
    return 0;
}

template <typename T, std::size_t N> class RingBuffer {
public:
    RingBuffer()
    {
        clear();
    }

    void add(const T& item)
    {
        m_buffer[m_head] = item;
        advance(m_head);
        if (m_head == m_tail) {
            advance(m_tail);
        }
    }

    const T& lastItem()
    {
        return m_buffer[m_tail];
    }

    void clear()
    {
        m_tail = m_head = 0;
    }

private:
    static const std::size_t BUFSIZE = N + 1;

    void advance(std::size_t& ptr)
    {
        ptr = (ptr + 1) % BUFSIZE;
    }

    T m_buffer[BUFSIZE];
    std::size_t m_head;
    std::size_t m_tail;
};

} // namespace helperfunctions
} // namespace amaze
} // namespace marengo
