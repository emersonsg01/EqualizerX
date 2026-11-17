#include "eqx/ipc/line_buffer.hpp"

#include <gtest/gtest.h>

using eqx::ipc::LineBuffer;

TEST(LineBuffer, SplitsCompleteLines) {
    LineBuffer buffer;
    ASSERT_TRUE(buffer.append("PING\nSTATUS\n"));
    EXPECT_EQ(buffer.nextLine(), "PING");
    EXPECT_EQ(buffer.nextLine(), "STATUS");
    EXPECT_FALSE(buffer.nextLine().has_value());
}

TEST(LineBuffer, KeepsPartialLineUntilNewline) {
    LineBuffer buffer;
    ASSERT_TRUE(buffer.append("VER"));
    EXPECT_FALSE(buffer.nextLine().has_value());
    ASSERT_TRUE(buffer.append("SION\n"));
    EXPECT_EQ(buffer.nextLine(), "VERSION");
}

TEST(LineBuffer, StripsCarriageReturn) {
    LineBuffer buffer;
    ASSERT_TRUE(buffer.append("PING\r\n"));
    EXPECT_EQ(buffer.nextLine(), "PING");
}

TEST(LineBuffer, AllowsEmptyLines) {
    LineBuffer buffer;
    ASSERT_TRUE(buffer.append("\n"));
    EXPECT_EQ(buffer.nextLine(), "");
}

TEST(LineBuffer, RejectsOversizedLine) {
    LineBuffer buffer;
    const std::string huge(LineBuffer::kMaxLineLength + 1, 'x');
    EXPECT_FALSE(buffer.append(huge));
    EXPECT_EQ(buffer.pendingBytes(), 0u);
}

TEST(LineBuffer, AcceptsLineAtMaximumLength) {
    LineBuffer buffer;
    const std::string line(LineBuffer::kMaxLineLength, 'x');
    ASSERT_TRUE(buffer.append(line));
    ASSERT_TRUE(buffer.append("\n"));
    EXPECT_EQ(buffer.nextLine(), line);
}

TEST(MakeLine, ReplacesEmbeddedNewlinesAndTerminates) {
    EXPECT_EQ(eqx::ipc::makeLine("a\nb\rc"), "a b c\n");
    EXPECT_EQ(eqx::ipc::makeLine(""), "\n");
}
