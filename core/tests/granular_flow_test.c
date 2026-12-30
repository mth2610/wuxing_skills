// Production composer, dynamic owner pool and GPU upload spans with headless sinks.
#include <stdlib.h>

int main(void)
{
    if (system("python3 core/tests/test_granular_flow.py") != 0) return 1;
    if (system("python3 core/tests/test_granular_pool.py") != 0) return 1;
    return system("python3 core/tests/test_granular_gpu.py") != 0;
}
