/*
 * cubemap_to_optifine.cpp
 *
 * Converts a horizontal-cross cubemap image into a single combined image
 * compatible with the modern Minecraft OptiFine custom sky format.
 *
 * Input: horizontal-cross cubemap (4 wide x 3 tall grid)
 *
 *   [ · ][UP ][ · ][ · ]
 *   [WST][NRT][EST][STH]
 *   [ · ][DWN][ · ][ · ]
 *
 * Output: single PNG in OptiFine's 3x2 grid layout
 *
 *   [Bottom][Top   ][South]
 *   [West  ][North ][East ]
 *
 * Output resolution scales with face size:
 *   width  = faceSize * 3
 *   height = faceSize * 2
 *
 * Usage:
 *   cubemap_to_optifine <input_image> [output_file]
 *
 * Dependencies: stb_image.h and stb_image_write.h (single-header libs)
 *   Download from: https://github.com/nothings/stb
 *
 * Build (Linux/macOS):
 *   g++ -std=c++17 -O2 -o cubemap_to_optifine cubemap_to_optifine.cpp
 *
 * Build (Windows - MSVC):
 *   cl /std=c++17 /O2 cubemap_to_optifine.cpp /Fe:cubemap_to_optifine.exe
 *
 * Build (Windows - MinGW):
 *   g++ -std=c++17 -O2 -o cubemap_to_optifine.exe cubemap_to_optifine.cpp
 */

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"

#include <iostream>
#include <string>
#include <vector>
#include <filesystem>
#include <cstring>

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Cubemap face descriptors
//
// srcCol / srcRow: position in the 4x3 horizontal-cross input grid
// dstCol / dstRow: position in the 3x2 OptiFine output grid
//
//  OptiFine output layout (matching your example image):
//    col 0      col 1      col 2
//  +----------+----------+----------+
//  | Bottom   | Top      | South    |  row 0
//  +----------+----------+----------+
//  | West     | North    | East     |  row 1
//  +----------+----------+----------+
// ---------------------------------------------------------------------------
struct FaceDef {
    const char* name;
    int srcCol, srcRow; // position in 4x3 input cross
    int dstCol, dstRow; // position in 3x2 output grid
};

static const FaceDef FACES[] = {
    { "bottom", 1, 2,  0, 0 },  // down  -> bottom (col0, row0)
    { "top",    1, 0,  1, 0 },  // up    -> top    (col1, row0)
    { "south",  3, 1,  2, 0 },  // south -> south  (col2, row0)
    { "west",   0, 1,  0, 1 },  // west  -> west   (col0, row1)
    { "north",  1, 1,  1, 1 },  // north -> north  (col1, row1)
    { "east",   2, 1,  2, 1 },  // east  -> east   (col2, row1)
};
static constexpr int NUM_FACES = 6;

// ---------------------------------------------------------------------------
static void printUsage(const char* argv0) {
    std::cerr
        << "Usage: " << argv0 << " <input_image> [output_file]\n\n"
        << "  <input_image>  Horizontal-cross cubemap (PNG/JPG/BMP/TGA).\n"
        << "                 Must be 4:3 aspect ratio with square faces.\n"
        << "  [output_file]  Output PNG path (default: optifine_sky.png).\n";
}

static bool blitFace(
    const unsigned char* src, int srcW, int srcH, int ch, int faceSize,
    int srcCol, int srcRow,
    unsigned char*       dst, int dstW,
    int dstCol, int dstRow)
{
    int sx = srcCol * faceSize;
    int sy = srcRow * faceSize;
    int dx = dstCol * faceSize;
    int dy = dstRow * faceSize;

    if (sx + faceSize > srcW || sy + faceSize > srcH) {
        std::cerr << "Error: source face (" << srcCol << "," << srcRow
                  << ") is outside the input image bounds.\n";
        return false;
    }

    for (int row = 0; row < faceSize; ++row) {
        const unsigned char* srcLine = src + ((sy + row) * srcW + sx) * ch;
        unsigned char*       dstLine = dst + ((dy + row) * dstW + dx) * ch;
        std::memcpy(dstLine, srcLine, static_cast<size_t>(faceSize) * ch);
    }
    return true;
}

// ---------------------------------------------------------------------------
int main(int argc, char* argv[]) {
    std::string inputPath;
    std::string outputPath;

    if (argc >= 2) {
        // Paths supplied as command-line arguments (drag-and-drop / scripting)
        inputPath  = argv[1];
        outputPath = (argc >= 3) ? argv[2] : "optifine_sky.png";
    } else {
        // Interactive mode: prompt the user
        std::cout << "=== Cubemap to OptiFine Converter ===\n\n";

        std::cout << "Input cubemap image path: ";
        std::getline(std::cin, inputPath);

        // Strip surrounding quotes in case the user drags a file into the terminal
        if (inputPath.size() >= 2 && inputPath.front() == '"' && inputPath.back() == '"')
            inputPath = inputPath.substr(1, inputPath.size() - 2);

        std::cout << "Output file path (leave blank for optifine_sky.png): ";
        std::getline(std::cin, outputPath);

        if (outputPath.empty())
            outputPath = "optifine_sky.png";

        std::cout << "\n";
    }

    int srcW = 0, srcH = 0, ch = 0;
    unsigned char* src = stbi_load(inputPath.c_str(), &srcW, &srcH, &ch, 0);
    if (!src) {
        std::cerr << "Error: could not load \"" << inputPath << "\"\n"
                  << "       " << stbi_failure_reason() << "\n";
        return 1;
    }

    std::cout << "Loaded: " << inputPath
              << " (" << srcW << "x" << srcH << ", " << ch << "ch)\n";

    if (srcW % 4 != 0 || srcH % 3 != 0) {
        std::cerr << "Error: image (" << srcW << "x" << srcH
                  << ") is not divisible by 4 (width) and 3 (height).\n"
                  << "       Horizontal-cross cubemaps must have a 4:3 aspect ratio.\n";
        stbi_image_free(src);
        return 1;
    }

    int faceW = srcW / 4;
    int faceH = srcH / 3;
    if (faceW != faceH) {
        std::cerr << "Error: faces are not square (" << faceW << "x" << faceH << ").\n";
        stbi_image_free(src);
        return 1;
    }

    const int faceSize = faceW;
    const int dstW     = faceSize * 3;
    const int dstH     = faceSize * 2;

    std::cout << "  Face size  : " << faceSize << "x" << faceSize << " px\n"
              << "  Output size: " << dstW << "x" << dstH << " px\n\n";

    std::vector<unsigned char> dst(static_cast<size_t>(dstW) * dstH * ch, 0);

    for (int i = 0; i < NUM_FACES; ++i) {
        const FaceDef& f = FACES[i];
        std::cout << "  " << f.name << ": src(" << f.srcCol << "," << f.srcRow
                  << ") -> dst(" << f.dstCol << "," << f.dstRow << ")\n";

        if (!blitFace(src, srcW, srcH, ch, faceSize,
                      f.srcCol, f.srcRow,
                      dst.data(), dstW,
                      f.dstCol, f.dstRow)) {
            stbi_image_free(src);
            return 1;
        }
    }

    stbi_image_free(src);

    fs::path outPath(outputPath);
    if (outPath.has_parent_path() && !outPath.parent_path().empty()) {
        std::error_code ec;
        fs::create_directories(outPath.parent_path(), ec);
        if (ec) {
            std::cerr << "Error creating output directory: " << ec.message() << "\n";
            return 1;
        }
    }

    int ok = stbi_write_png(outputPath.c_str(), dstW, dstH, ch, dst.data(), dstW * ch);
    if (!ok) {
        std::cerr << "Error: failed to write \"" << outputPath << "\"\n";
        return 1;
    }

    std::cout << "\nDone! -> \"" << outputPath << "\" (" << dstW << "x" << dstH << " px)\n";

    // Keep the window open if launched by double-click (no args)
    if (argc < 2) {
        std::cout << "\nPress Enter to exit...";
        std::cin.get();
    }

    return 0;
}