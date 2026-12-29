// Standalone C++17 check: build with source/ on the include path and run in a scratch folder.
#include "platform/switch/SwitchSaveFile.hpp"

#include <cassert>
#include <fstream>

int main()
{
    namespace fs = std::filesystem;
    const fs::path directory = "switch_save_replace_test_data";
    if (!fs::create_directory(directory))
        return 1;
    const auto path = directory / "options.dat";
    const auto pending = directory / "options.dat.tmp";
    const auto backup = directory / "options.dat.bak";
    const auto read = [&] { return std::ifstream(SwitchReadableSaveFile(path)).get(); };

    std::error_code error;
    std::ofstream(pending) << '1';
    SwitchPublishSaveFile(pending, path, error);
    assert(!error && read() == '1');
    SwitchPublishSaveFile(pending, path, error);
    assert(error && read() == '1');

    fs::rename(path, backup);
    assert(read() == '1');
    std::ofstream(pending) << '2';
    SwitchPublishSaveFile(pending, path, error);
    assert(!error && read() == '2' && !fs::exists(backup));

    std::ofstream(pending) << '3';
    SwitchPublishSaveFile(pending, path, error);
    assert(!error && read() == '3' && !fs::exists(backup));
    fs::remove(path);
    fs::remove(directory);
}
