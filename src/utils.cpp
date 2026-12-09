#include "utils.h"

#include <cmath>
#include <numbers>
#include <random>
#include <string>

namespace marengo {
namespace amaze {
namespace utils {

double cosine(double degrees)
{
    return std::cos(degrees * (std::numbers::pi / 180.0));
}

double sine(double degrees)
{
    return std::sin(degrees * (std::numbers::pi / 180.0));
}

std::mt19937& randomGenerator()
{
    static std::mt19937 gen { std::random_device {}() };
    return gen;
}

void seedRandom(unsigned int seed)
{
    randomGenerator().seed(seed);
}

uint8_t rnd(uint8_t max)
{
    if (max < 2) {
        return 0;
    }
    std::uniform_int_distribution<> distrib(0, max - 1);
    return static_cast<uint8_t>(distrib(randomGenerator()));
}

} // namespace helperfunctions
} // namespace amaze
} // namespace marengo
