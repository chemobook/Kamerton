#pragma once
// A minimal test frame: TEST(name) { CHECK(...); }  - each test starts with fresh fakes.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "idf.h"

struct TestCase { const char *name; void (*fn)(); };
std::vector<TestCase> &tests();
extern int g_fails, g_checks;
void fresh();                      // fakes as after power-on
struct Reg { Reg(const char *n, void (*f)()) { tests().push_back({n, f}); } };
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#define TEST(name) static void CAT(t_, __LINE__)(); static Reg CAT(r_, __LINE__)(name, CAT(t_, __LINE__)); static void CAT(t_, __LINE__)()
#define CHECK(c) do { ++g_checks; if (!(c)) { ++g_fails; printf("    FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, tol) CHECK(std::fabs(double(a) - double(b)) <= (tol))
