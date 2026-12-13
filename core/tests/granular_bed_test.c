// Compile the production bed code against headless draw and promotion stubs.
#include <stdlib.h>

int main(void)
{
    return system("python3 core/tests/test_granular_bed.py") == 0 ? 0 : 1;
}
