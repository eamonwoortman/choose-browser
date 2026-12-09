#pragma once
#include <string>
#include <type_traits>

namespace testing {

using TestFn = void (*)();

struct Registrar {
    Registrar(const char* name, TestFn fn);
};

void Fail(const char* file, int line, const std::string& message);
std::string Describe(const std::wstring& v);
std::string Describe(const std::string& v);
template <typename T>
std::string Describe(const T& v) {
    if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
        return std::to_string(static_cast<long long>(v));
    } else {
        return "?";
    }
}

template <typename A, typename B>
void CheckEq(const A& a, const B& b, const char* file, int line, const char* expr) {
    if (!(a == b)) {
        Fail(file, line, std::string(expr) + " (" + Describe(a) + " vs " + Describe(b) + ")");
    }
}

}  // namespace testing

#define TEST(name)                                                  \
    static void name();                                             \
    static const ::testing::Registrar name##_registrar(#name, name); \
    static void name()

#define CHECK(expr) \
    do { if (!(expr)) ::testing::Fail(__FILE__, __LINE__, #expr); } while (0)

#define CHECK_EQ(a, b) ::testing::CheckEq((a), (b), __FILE__, __LINE__, #a " == " #b)
