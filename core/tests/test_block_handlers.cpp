// The sketch generator and the Live interpreter handle the same blocks (#199): a block
// forgotten by one of them would make the uploaded program and the Live mode disagree.
#include "emboite/blocks.hpp"
#include "emboite/codegen.hpp"
#include "emboite/live.hpp"

#include <gtest/gtest.h>

#include <set>
#include <string>

namespace {

using emboite::BlockCatalog;
using emboite::BlockShape;
using emboite::HandledBlocks;

bool isValue(BlockShape shape) {
    return shape == BlockShape::Reporter || shape == BlockShape::Boolean;
}

/// Catalog blocks of each kind; hats start scripts, so no back end lists them.
HandledBlocks catalogBlocks() {
    HandledBlocks blocks;
    for (const auto& block : BlockCatalog::builtin().blocks()) {
        if (block.shape != BlockShape::Hat) {
            (isValue(block.shape) ? blocks.values : blocks.statements).insert(block.type);
        }
    }
    return blocks;
}

TEST(BlockHandlers, SketchGeneratorHandlesEveryBlock) {
    const HandledBlocks catalog = catalogBlocks();
    const HandledBlocks sketch = emboite::codegen::handledBlocks();

    EXPECT_EQ(sketch.statements, catalog.statements);
    EXPECT_EQ(sketch.values, catalog.values);
}

TEST(BlockHandlers, LiveInterpreterHandlesEveryBlock) {
    const HandledBlocks catalog = catalogBlocks();
    const HandledBlocks live = emboite::live::Interpreter::handledBlocks();

    EXPECT_EQ(live.statements, catalog.statements);
    EXPECT_EQ(live.values, catalog.values);
}

} // namespace
