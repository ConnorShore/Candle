-- rapidyaml built as a static lib, with the c4core sources it ships under ext/c4core.src.
-- Relative paths resolve against THIS script's directory, so the pristine
-- submodule at Candle/vendor/rapidyaml is addressed as "rapidyaml/...".
-- Include it as <ryml.hpp>, plus <ryml_std.hpp> for std::string interop; headers that only name its types can use <c4/yml/fwd.hpp>.
-- C4_USE_ASSERT and RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS are workspace-wide in the root premake5.lua, since both change declarations.

-- Upstream's ext/c4core.src.txt is a plain path list, so parsing it lets a submodule bump pick up new files unedited.
local function c4coreSources()
   local manifest = _SCRIPT_DIR .. "/rapidyaml/ext/c4core.src.txt"

   local file = io.open(manifest, "r")
   if not file then
      error("rapidyaml: cannot open " .. manifest ..
            "\n  Is the submodule initialized? git submodule update --init")
   end

   local sources = {}
   for line in file:lines() do
      local path = line:match("^%s*(%S+)%s*$")
      -- The natvis file only means something to an exe's linker
      if path and not path:match("%.natvis$") then
         sources[#sources + 1] = "rapidyaml/ext/c4core.src/" .. path
      end
   end
   file:close()

   if #sources == 0 then
      error("rapidyaml: no files listed in " .. manifest ..
            "\n  Upstream layout changed -- find where the c4core sources are listed now.")
   end

   table.sort(sources)
   return sources
end

project "rapidyaml"
   kind "StaticLib"
   language "C++"
   cppdialect "C++17"

   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir    ("%{wks.location}/bin/int/" .. outputdir .. "/%{prj.name}")

   multiprocessorcompile "On"

   includedirs
   {
      "rapidyaml/src",
      "rapidyaml/ext/c4core.src",
      "../../src",   -- Only for Candle/Core/Memory/GlobalAllocation.h, which is self-contained
   }

   files
   {
      "rapidyaml/src/ryml.hpp",
      "rapidyaml/src/ryml_std.hpp",
      "rapidyaml/src/c4/yml/**.hpp",
      "rapidyaml/src/c4/yml/**.cpp",
      "RymlAllocator.cpp",
   }

   files(c4coreSources())

   filter "system:windows"
      systemversion "latest"

   -- Runtime library must match Candle's per-config settings exactly, or the
   -- final link fails with LNK2038 RuntimeLibrary mismatch.
   filter "configurations:Debug"
      runtime "Debug"
      symbols "On"

   filter "configurations:Release"
      runtime "Release"
      optimize "On"

   filter "configurations:Profile"
      runtime "Release"
      optimize "On"
      symbols "On"

   -- No NDEBUG, unlike the other vendors: ryml's asserts follow C4_USE_ASSERT, and c4core's headers also read NDEBUG,
   -- so defining it here alone would compile this lib's copies of their inline functions differently from Candle's.
   filter "configurations:Dist"
      runtime "Release"
      staticruntime "On"
      optimize "On"
      symbols "Off"

   filter {}
