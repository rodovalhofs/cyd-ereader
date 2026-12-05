#include <unity.h>
#include "core/Status.h"
#include "text/Utf8.h"
#include "text/Cp1252.h"
#include "text/Encoding.h"
#include "text/Collation.h"
#include "store/FileSystem.h"
#include "store/MemFileSystem.h"
#include "store/AtomicWrite.h"
#include "store/KeyValue.h"
#include "store/BookId.h"
#include "store/BookFiles.h"
#include "store/Settings.h"
#include "font/FontMetrics.h"
#include "font/VlwMetrics.h"
#include "flow/FlowSource.h"
#include "flow/TxtFlow.h"
#include "layout/Layout.h"
#include "layout/Hyphenator.h"
#include "reader/ReaderSession.h"
#include "reader/ProgressSaver.h"
#include "reader/TapZone.h"
#include "library/FolderListing.h"
#include "power/PowerPolicy.h"
#include "power/BatteryGauge.h"
#include "diag/TimingStats.h"

void setUp() {}
void tearDown() {}

static void test_headers_compile() {
  cyd::font::FixedMetrics fm(8, 16, 12);
  TEST_ASSERT_EQUAL_UINT16(8, fm.advance(U'a'));
  cyd::layout::NoHyphenation nh;
  TEST_ASSERT_EQUAL_UINT8(0, nh.breaks(nullptr, 0, nullptr, 0));
  TEST_ASSERT_TRUE(true);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_headers_compile);
  return UNITY_END();
}
