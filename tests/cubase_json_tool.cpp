// currentern-cubase-json: writes or checks cubase.json from the touchpoint table (src/cubase/touchpoints.cpp).
//   currentern-cubase-json --write <path>     write the file
//   currentern-cubase-json --check <path>     exit 0 when the file equals the table's output, 1 otherwise
// Build: cmake --build build --target currentern-cubase-json
#include "cubase/touchpoints_json.h"

#include <cstdio>
#include <cstring>
#include <string>

int main(int argc, char** argv)
{
    if (argc != 3 || (std::strcmp(argv[1], "--write") != 0 && std::strcmp(argv[1], "--check") != 0)) {
        std::fprintf(stderr, "usage: currentern-cubase-json --write|--check <path to cubase.json>\n");
        return 2;
    }
    if (std::strcmp(argv[1], "--write") == 0) {
        if (!currentern::cubase::writeCubaseJson(argv[2])) {
            std::fprintf(stderr, "cannot write %s\n", argv[2]);
            return 1;
        }
        std::printf("wrote %s\n", argv[2]);
        return 0;
    }
    const std::string why = currentern::cubase::compareCubaseJson(argv[2]);
    if (!why.empty()) {
        std::fprintf(stderr, "%s\n", why.c_str());
        return 1;
    }
    std::printf("%s matches the touchpoint table\n", argv[2]);
    return 0;
}
