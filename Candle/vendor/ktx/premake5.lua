-- KTX-Software's libktx with write support (upstream's ktx target) built as a static lib.
-- Relative paths resolve against THIS script's directory, so the pristine
-- submodule at Candle/vendor/ktx is addressed as "ktx/...".
-- Include it as <ktx.h>, with KHRONOS_STATIC defined, or every KTX_API function is declared dllimport.

-- Upstream's source lists are plain path lists, so parsing them lets a submodule bump pick up new files unedited.
local function ktxCMakeSourceList(cmake, cmakeLists, setName)
   local list = cmake:match("set%(%s*" .. setName .. "(.-)%)")
   if not list then
      error("ktx: no set(" .. setName .. " ...) in " .. cmakeLists ..
            "\n  Upstream layout changed -- find where libktx's sources are listed now.")
   end

   local paths = {}
   for path in list:gmatch("%S+") do
      paths[#paths + 1] = path
   end
   return paths
end

local function ktxSources()
   local cmakeLists = _SCRIPT_DIR .. "/ktx/CMakeLists.txt"

   local file = io.open(cmakeLists, "r")
   if not file then
      error("ktx: cannot open " .. cmakeLists ..
            "\n  Is the submodule initialized? git submodule update --init")
   end
   local cmake = file:read("*a")
   file:close()

   -- ASTC decode needs astc-encoder and spawns its own threads; ETC unpack serves only GL upload, under a GL-only licence.
   local excluded = { ["lib/astc_codec.cpp"] = true, ["lib/etcunpack.cxx"] = true }

   -- texture1.c comes from upstream's KTX_FEATURE_KTX1 block and the rest from its enable_write block,
   -- not from either source list. KTX_FEATURE_WRITE drops texture1.c's writer stubs, so writer1.c is needed too.
   local sources = {
      "ktx/lib/texture1.c",
      "ktx/lib/texture1.h",
      "ktx/lib/writer1.c",
      "ktx/lib/writer2.c",
      "ktx/lib/basis_encode.cpp",
   }

   -- The BasisU encoder is required even without Basis compression: under KTX_FEATURE_WRITE,
   -- miniz_wrapper.cpp stops defining miniz and links the encoder's copy instead.
   for _, setName in ipairs({ "KTX_MAIN_SRC", "BASISU_ENCODER_CXX_SRC" }) do
      for _, path in ipairs(ktxCMakeSourceList(cmake, cmakeLists, setName)) do
         if not excluded[path] then
            sources[#sources + 1] = "ktx/" .. path
         end
      end
   end

   table.sort(sources)
   return sources
end

project "ktx"
   kind "StaticLib"
   language "C++"
   cdialect "C11"
   cppdialect "C++17"

   targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
   objdir    ("%{wks.location}/bin/int/" .. outputdir .. "/%{prj.name}")

   multiprocessorcompile "On"

   -- other_include also carries upstream's own glm, VMA and stb copies; it must never reach a Candle project.
   includedirs
   {
      "ktx/include",
      "ktx/external",
      "ktx/external/basisu",
      "ktx/external/basisu/transcoder",
      "ktx/external/basisu/zstd",
      "ktx/utils",
      "ktx/other_include",
      ".",
   }

   files(ktxSources())

   -- Upstream's ktx settings. The encoder won't compile without BASISD_SUPPORT_KTX2, but libktx still parses
   -- the KTX2 container itself. ktx.h doesn't check KTX_FEATURE_WRITE, so Candle doesn't need it defined.
   defines
   {
      "KHRONOS_STATIC",
      "LIBKTX",
      "KTX_FEATURE_WRITE",
      "BASISD_SUPPORT_FXT1=0",
      "BASISD_SUPPORT_KTX2=1",
      "BASISD_SUPPORT_KTX2_ZSTD=0",
      "BASISU_SUPPORT_SSE=1",
      "BASISU_SUPPORT_OPENCL=0",
   }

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

   -- libktx and basisu use assert(), so NDEBUG turns them off where CDL_ENABLE_ASSERTS is off too.
   filter "configurations:Dist"
      defines { "NDEBUG" }
      runtime "Release"
      staticruntime "On"
      optimize "On"
      symbols "Off"

   filter {}
