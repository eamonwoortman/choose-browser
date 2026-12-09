#include "test.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <windows.h>

namespace {

struct Entry {
    const char* name;
    testing::TestFn fn;
};

std::vector<Entry>& Registry() {
    static std::vector<Entry> entries;
    return entries;
}

std::vector<std::string>* g_failures = nullptr;

}  // namespace

namespace testing {

Registrar::Registrar(const char* name, TestFn fn) {
    Registry().push_back({name, fn});
}

void Fail(const char* file, int line, const std::string& message) {
    if (g_failures) g_failures->push_back(std::string(file) + ":" + std::to_string(line) + " " + message);
}

std::string Describe(const std::string& v) { return "\"" + v + "\""; }

std::string Describe(const std::wstring& v) {
    if (v.empty()) return "\"\"";
    int n = WideCharToMultiByte(CP_UTF8, 0, v.data(), static_cast<int>(v.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, v.data(), static_cast<int>(v.size()), out.data(), n, nullptr, nullptr);
    return "\"" + out + "\"";
}

}  // namespace testing

int main(int argc, char** argv) {
    const char* prefix = argc > 1 ? argv[1] : "";
    int ran = 0;
    int failed = 0;
    for (const Entry& e : Registry()) {
        if (std::strncmp(e.name, prefix, std::strlen(prefix)) != 0) continue;
        std::vector<std::string> failures;
        g_failures = &failures;
        e.fn();
        g_failures = nullptr;
        ++ran;
        if (failures.empty()) {
            std::printf("PASS %s\n", e.name);
        } else {
            ++failed;
            for (const std::string& f : failures) std::printf("FAIL %s: %s\n", e.name, f.c_str());
        }
    }
    if (ran == 0) {
        std::printf("No tests match '%s'\n", prefix);
        return 2;
    }
    std::printf("%d run, %d failed\n", ran, failed);
    return failed == 0 ? 0 : 1;
}
