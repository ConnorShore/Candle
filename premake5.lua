workspace "Candle"
   architecture "x86_64"
   configurations { "Debug", "Release", "Profile", "Dist" }
   cppdialect "C++23"
   startproject "Sandbox"

   -- Workspace-wide: each changes declarations or inline definitions, so every TU including glm or vulkan.hpp must agree.
   -- OUT_OF_DATE_AS_SUCCESS makes acquire/present return eErrorOutOfDateKHR instead of throwing it.
   -- DEPTH_ZERO_TO_ONE makes glm's projections output Vulkan's [0, 1] depth range instead of OpenGL's [-1, 1].
   defines { "GLM_FORCE_CTOR_INIT", "GLM_FORCE_DEPTH_ZERO_TO_ONE", "VULKAN_HPP_NO_STRUCT_CONSTRUCTORS", "VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS" }

   -- Workspace-wide because ApplicationSpecification's default reads it in every TU; packaging will point Dist at a staged copy.
   -- Built in Lua rather than with %{wks.location}, which premake rewrites relative to each project.
   defines { 'CDL_ENGINE_ASSET_DIR="' .. path.join(_MAIN_SCRIPT_DIR, "Candle/res") .. '"' }

   -- Workspace-wide: rapidyaml marks functions noexcept only when its asserts are off, and noexcept is part of a function's
   -- type, so the lib and every TU including ryml must agree. The exceptions define changes what ryml's error.hpp declares,
   -- and makes a malformed file throw ryml::ExceptionParse instead of aborting.
   defines { "RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS" }

   -- C4_USE_ASSERT follows CDL_ENABLE_ASSERTS; left alone it would follow NDEBUG, which only the vendor libs define.
   filter "configurations:not Dist"
      defines { "CDL_ENABLE_ASSERTS", "C4_USE_ASSERT=1" }

   filter "configurations:Dist"
      defines { "C4_USE_ASSERT=0" }

   -- Workspace-wide so every TU including Tracy.hpp agrees; a mismatch is silent ODR breakage.
   -- No TRACY_ON_DEMAND: it drops everything before the viewer connects, which hides startup.
   filter "configurations:Profile"
      defines { "TRACY_ENABLE", "CDL_PROFILE_ENABLED" }
   filter {}

outputdir = "%{cfg.buildcfg}-%{cfg.system}-%{cfg.architecture}"

group "Vendors"
   include "Candle/vendor/SDL3"
   include "Candle/vendor/imgui"
   include "Candle/vendor/tracy"
   include "Candle/vendor/SPIRV-Reflect"
   include "Candle/vendor/VMA"
   include "Candle/vendor/stb"
   include "Candle/vendor/ktx"
   include "Candle/vendor/rapidyaml"
group ""

include "Candle"
include "Sandbox"
include "Candle-Test"