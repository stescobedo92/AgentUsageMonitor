#pragma once

#include "collectors/readers.h"

#include <gtest/gtest.h>

#include <fstream>
#include <random>

namespace aum::test {

namespace fs = std::filesystem;

class TemporaryDirectory : public ::testing::Test {
protected:
    fs::path directory;

    void SetUp() override {
        const auto root = fs::canonical(fs::temp_directory_path());
        std::random_device random;
        for (int attempt = 0; attempt < 5; ++attempt) {
            const auto path = root / ("aum-test-" + std::to_string(random()));
            if (fs::create_directory(path)) {
                directory = path;
                return;
            }
        }
        FAIL() << "No temporary directory available";
    }

    void TearDown() override {
        if (!directory.empty()) {
            std::error_code error;
            fs::remove_all(directory, error);
            EXPECT_FALSE(error);
        }
    }

    static void write(const fs::path& path, std::string_view body) {
        std::ofstream stream(path, std::ios::binary);
        ASSERT_TRUE(stream << body);
        stream.close();
        ASSERT_TRUE(stream);
    }
};

// A token whose worker has already been asked to stop.
inline StopToken stoppedToken() {
    StopToken token;
    { const Worker worker([&](const StopToken& own) { token = own; }); }
    return token;
}

} // namespace aum::test
