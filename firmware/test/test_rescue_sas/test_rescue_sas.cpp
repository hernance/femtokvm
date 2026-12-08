#include <unity.h>
#include <cstring>
#include "rescue_sas.h"

// 60 bits all-ones -> all '9' (BASE32 index 31), grouped xxxx-xxxx-xxxx
void test_all_ones(void) {
    char out[16];
    sas_encode(0x0FFFFFFFFFFFFFFFull, out);
    TEST_ASSERT_EQUAL_STRING("9999-9999-9999", out);
}
// 60 bits all-zero -> all 'a' (BASE32 index 0)
void test_all_zero(void) {
    char out[16];
    sas_encode(0, out);
    TEST_ASSERT_EQUAL_STRING("aaaa-aaaa-aaaa", out);
}
// width + dash positions + NUL + alphabet
void test_shape(void) {
    char out[16];
    sas_encode(0x0123456789ABCDEull, out);
    TEST_ASSERT_EQUAL_UINT32(14, strlen(out));
    TEST_ASSERT_EQUAL_CHAR('-', out[4]);
    TEST_ASSERT_EQUAL_CHAR('-', out[9]);
    for (int i = 0; i < 14; ++i)
        if (i != 4 && i != 9)
            TEST_ASSERT_NOT_NULL(strchr("abcdefghjklmnpqrstuvwxyz23456789", out[i]));
}
int main(int,char**){ UNITY_BEGIN();
    RUN_TEST(test_all_ones); RUN_TEST(test_all_zero); RUN_TEST(test_shape);
    return UNITY_END(); }
