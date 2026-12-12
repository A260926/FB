#include "croncpp.h"
#include <ctime>
#include <iostream>

static std::time_t starting_stamp(int month, int day)
{
    std::tm start{};
    start.tm_year = 2024 - 1900;
    start.tm_mon = month - 1;
    start.tm_mday = day;
    start.tm_isdst = -1;
    return std::mktime(&start);
}

int main()
{
    try {
        auto plan = cron::make_cron("0 25 17 31 APR TUE");
        std::time_t start = starting_stamp(4, 1);
        auto event = cron::cron_next(plan, start);
        std::tm result;
        cron::utils::time_to_tm(&event, &result);
        std::cout << "April close " << cron::utils::to_string(result) << '\n';
    } catch (cron::bad_cronexpr const& error) {
        std::cout << "April close rejected: " << error.what() << '\n';
    }

    auto dense = cron::make_cron("0 20 16 * * ?");
    auto sparse = cron::make_cron("0 20 16 LW 2 ?");
    for (auto const* plan : {&dense, &sparse}) {
        auto begin = std::clock();
        std::time_t check = 0;
        auto const jan = starting_stamp(1, 1);
        for (std::time_t i = 0; i < 3000; ++i) {
            auto const query = jan + i * 21600;
            auto const actual = cron::cron_next(*plan, query);
            check += actual % 97;
        }
        std::cout << (plan == &dense ? "Daily" : "Sparse") << " query CPU "
                  << (double)(std::clock() - begin) / CLOCKS_PER_SEC
                  << " s (" << check << ")\n";
    }
}
