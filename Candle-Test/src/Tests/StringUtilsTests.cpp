// The string helpers behind console command names.

#include "TestFramework.h"
#include "TestHelpers.h"

#include <Candle/Core/StringUtils.h>

#include <string>

using namespace Candle;
using Candle::Test::Type::Unit;

CDL_TEST_CASE(StringUtils, ToLowerLowersLettersAndNothingElse, Unit)
{
	CDL_EXPECT_EQ(ToLower("Debug.FRAME_2"), "debug.frame_2");
	CDL_EXPECT_EQ(ToLower("already lower"), "already lower");
	CDL_EXPECT_EQ(ToLower(""), "");
}

// Bytes above 127 are negative as plain chars, which std::tolower must never be handed
CDL_TEST_CASE(StringUtils, ToLowerLeavesNonAsciiBytesAlone, Unit)
{
	CDL_EXPECT_EQ(ToLower("\xC3\x89T\xC3\x89"), "\xC3\x89t\xC3\x89");
}
