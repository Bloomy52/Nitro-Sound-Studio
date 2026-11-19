#include "catalog_json.h"
#include "sdat_catalog.h"

#include <iostream>
#include <string_view>

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
    constexpr std::wstring_view inspect = L"inspect";
    constexpr std::wstring_view json = L"--json";
#else
int main(int argc, char* argv[]) {
    constexpr std::string_view inspect = "inspect";
    constexpr std::string_view json = "--json";
#endif
    if (argc != 4 || argv[1] != inspect || argv[3] != json) {
        std::cerr << "Usage: ds-studio inspect <file.sdat> --json\n";
        return 2;
    }
    try {
        const auto catalog = ds_studio::inspect_sdat(argv[2]);
        ds_studio::write_catalog_json(std::cout, catalog);
        std::cout.flush();
        if (!std::cout) {
            std::cerr << "io_error: Cannot write catalog output\n";
            return 1;
        }
    } catch (const ds_studio::CatalogError& error) {
        std::cerr << ds_studio::error_name(error.code()) << ": " << error.what() << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
