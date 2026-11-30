// rapidyaml as Candle configures it: Platform::Init points its allocations at Candle::Memory, and the workspace-wide
// RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS turns a parse error into an exception instead of an abort.

#include "TestFramework.h"

#include <ryml.hpp>
#include <ryml_std.hpp>

#include <string>

using Candle::Test::Type::Unit;

// The runner calls Platform::Init like the app does, so a default-constructed Callbacks still holds ryml's malloc pair
CDL_TEST_CASE(RapidYaml, AllocatesThroughCandleMemory, Unit)
{
	const ryml::Callbacks& installed = ryml::get_callbacks();
	const ryml::Callbacks defaults;
	CDL_EXPECT(installed.m_allocate != defaults.m_allocate);
	CDL_EXPECT(installed.m_free != defaults.m_free);

	ryml::Tree tree;
	CDL_EXPECT(tree.callbacks() == installed);
}

CDL_TEST_CASE(RapidYaml, ParsesAndEmitsABlock, Unit)
{
	ryml::Tree tree = ryml::parse_in_arena(ryml::to_csubstr("Properties:\n  Usage: Color\n  GenerateMips: true\n"));
	ryml::ConstNodeRef properties = tree.crootref()["Properties"];
	CDL_CHECK(properties.readable());
	CDL_EXPECT(properties["Usage"].val() == ryml::to_csubstr("Color"));

	bool generateMips = false;
	CDL_CHECK(properties.deserialize_child("GenerateMips", &generateMips));
	CDL_EXPECT(generateMips);

	// Read back what was emitted rather than comparing text, since ryml owns the exact formatting
	std::string emitted = ryml::emitrs_yaml<std::string>(tree);
	ryml::Tree reparsed = ryml::parse_in_arena(ryml::to_csubstr(emitted));
	CDL_EXPECT(reparsed.crootref()["Properties"]["Usage"].val() == ryml::to_csubstr("Color"));
}

// ryml's own error handler also prints the error to stderr before throwing
CDL_TEST_CASE(RapidYaml, MalformedInputThrowsInsteadOfAborting, Unit)
{
	bool threw = false;
	try
	{
		ryml::Tree tree = ryml::parse_in_arena(ryml::to_csubstr("Properties: [Usage, Color"));
	}
	catch (const ryml::ExceptionBasic&)
	{
		threw = true;
	}
	CDL_CHECK(threw);
}
