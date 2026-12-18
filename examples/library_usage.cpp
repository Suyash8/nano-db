#include <filesystem>
#include <iostream>

#include "nanodb/nanodb.hpp"

int main() {
    NanoDB db;
    db.insert(1700000000, 101.25);
    db.insert(1700000060, 101.40);
    db.insert(1700000120, 101.55);

    auto path = (std::filesystem::temp_directory_path() / "nanodb_example.nano").string();
    db.save(path);

    NanoDB loaded;
    loaded.load(path);
    std::filesystem::remove(path);

    auto points = loaded.query(1700000000, 1700000120);
    for (const auto& [ts, val] : points) {
        std::cout << ts << ": " << val << '\n';
    }
    return 0;
}
