#include "TestFramework.h"

#include <cstdio>

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    std::printf ("%d registered\n", (int) coretest::registry().size());

    int ran = 0;

    for (const auto& test : coretest::registry())
    {
        ++ran;
        std::printf ("run %s\n", test.name);
        const auto before = coretest::failures();
        test.fn();

        if (coretest::failures() == before)
            std::printf ("ok %s\n", test.name);
        else
            std::printf ("NOT-OK %s\n", test.name);
    }

    std::printf ("%d cases, %d checks, %d failures\n",
                 ran, coretest::checks(), coretest::failures());

    return coretest::failures() == 0 ? 0 : 1;
}
