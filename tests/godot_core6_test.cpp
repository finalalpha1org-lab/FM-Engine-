// FM Engine test: Godot core ports batch 6 — ErrorList, StreamPeer.
#include <core/ErrorList.h>
#include <core/StreamPeer.h>

#include <cmath>
#include <cstdio>
#include <string>

static int gPass = 0, gFail = 0;
#define CHECK(c, m) do { if (c) { ++gPass; } else { ++gFail; std::printf("FAIL: %s\n", m); } } while (0)

static void testErrorList() {
    CHECK(fm::OK == 0, "OK is 0");
    CHECK(fm::FAILED == 1, "FAILED is 1");
    CHECK(fm::ERR_FILE_NOT_FOUND == 7, "ERR_FILE_NOT_FOUND is 7");
    CHECK(fm::ERR_OUT_OF_MEMORY == 6, "ERR_OUT_OF_MEMORY is 6");
    CHECK(fm::ERR_PARSE_ERROR == 43, "ERR_PARSE_ERROR is 43");

    CHECK(std::string(fm::errorName(fm::OK)) == "OK", "errorName OK");
    CHECK(std::string(fm::errorName(fm::FAILED)) == "FAILED", "errorName FAILED");
    CHECK(std::string(fm::errorName(fm::ERR_FILE_NOT_FOUND)) == "ERR_FILE_NOT_FOUND",
          "errorName ERR_FILE_NOT_FOUND");
    CHECK(std::string(fm::errorName(fm::ERR_PARSE_ERROR)) == "ERR_PARSE_ERROR",
          "errorName ERR_PARSE_ERROR");
    CHECK(std::string(fm::errorName(fm::ERR_BUG)) == "ERR_BUG", "errorName ERR_BUG");
    CHECK(std::string(fm::errorName(fm::ERR_PRINTER_ON_FIRE)) == "ERR_PRINTER_ON_FIRE",
          "errorName ERR_PRINTER_ON_FIRE");
    CHECK(std::string(fm::errorName(static_cast<fm::Error>(999))) == "ERR_UNKNOWN",
          "unknown error returns ERR_UNKNOWN");
}

static void testStreamPeer() {
    // Basic put/get.
    fm::StreamPeerBuffer buf;
    CHECK(buf.getSize() == 0, "empty buffer initially");
    CHECK(buf.getPosition() == 0, "position 0");

    // put_data and get_data
    std::uint8_t data[] = {0x01, 0x02, 0x03, 0x04, 0x05};
    CHECK(buf.putData(data, 5) == fm::OK, "putData 5 bytes");
    CHECK(buf.getSize() == 5, "size 5 after put");
    CHECK(buf.getAvailableBytes() == 5, "5 available");

    std::uint8_t out[5];
    CHECK(buf.getData(out, 5) == fm::OK, "getData 5 bytes");
    CHECK(out[0] == 0x01 && out[4] == 0x05, "getData content correct");
    CHECK(buf.getAvailableBytes() == 0, "0 available after get");

    // getData on empty buffer
    CHECK(buf.getData(out, 1) == fm::ERR_FILE_EOF, "getData on empty returns EOF");

    // Typed put/get
    buf.clear();
    buf.putU8(0x42);
    buf.putU16(0x1234);
    buf.putU32(0xDEADBEEF);
    buf.putU64(0x0123456789ABCDEFULL);
    buf.putFloat(3.14f);
    buf.putDouble(2.71828);
    buf.putString("hello world");

    CHECK(buf.getSize() == 1 + 2 + 4 + 8 + 4 + 8 + (4 + 11),
          "size after typed puts");

    buf.seek(0);
    CHECK(buf.getU8() == 0x42, "getU8");
    CHECK(buf.getU16() == 0x1234, "getU16");
    CHECK(buf.getU32() == 0xDEADBEEF, "getU32");
    CHECK(buf.getU64() == 0x0123456789ABCDEFULL, "getU64");
    CHECK(std::fabs(buf.getFloat() - 3.14f) < 0.001f, "getFloat");
    CHECK(std::fabs(buf.getDouble() - 2.71828) < 0.0001, "getDouble");
    CHECK(buf.getString() == "hello world", "getString");

    // Big-endian
    buf.clear();
    buf.setBigEndian(true);
    CHECK(buf.isBigEndianEnabled(), "big-endian enabled");
    buf.putU16(0x1234);
    buf.seek(0);
    CHECK(buf.getU16() == 0x1234, "big-endian U16 round-trip");

    buf.setBigEndian(false);
    CHECK(!buf.isBigEndianEnabled(), "big-endian disabled");

    // put_partial_data
    buf.clear();
    int sent = 0;
    CHECK(buf.putPartialData(data, 5, sent) == fm::OK, "putPartialData OK");
    CHECK(sent == 5, "putPartialData sent 5");

    // get_partial_data
    int received = 0;
    std::uint8_t out2[5];
    CHECK(buf.getPartialData(out2, 5, received) == fm::OK, "getPartialData OK");
    CHECK(received == 5, "getPartialData received 5");
    CHECK(out2[0] == 0x01, "getPartialData content");

    // get_partial_data with more than available
    buf.clear();
    buf.putData(data, 3);
    received = 0;
    CHECK(buf.getPartialData(out2, 5, received) == fm::OK, "getPartialData partial OK");
    CHECK(received == 3, "getPartialData partial received 3");

    // seek / resize
    buf.clear();
    buf.putData(data, 5);
    buf.seek(2);
    CHECK(buf.getPosition() == 2, "seek to 2");
    CHECK(buf.getAvailableBytes() == 3, "3 available after seek");
    buf.resize(10);
    CHECK(buf.getSize() == 10, "resize to 10");

    // String with length
    buf.clear();
    buf.putString("short");
    CHECK(buf.getString() == "short", "short string round-trip");

    buf.clear();
    buf.putString("");
    CHECK(buf.getString() == "", "empty string round-trip");
}

int main() {
    testErrorList();
    testStreamPeer();

    std::printf("\nGodot core batch 6 test: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
