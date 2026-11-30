// Points rapidyaml's process-wide callbacks at Candle::Memory, which its default callbacks bypass with malloc and free.
// The error callbacks stay ryml's own: with RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS they print to stderr and throw
// ryml::ExceptionParse and friends, rather than aborting.
#include "Candle/Core/Memory/GlobalAllocation.h"

#include <ryml.hpp>

#include <new>

namespace {

	void* AllocateYaml(size_t size, void* /*hint*/, void* /*userData*/)
	{
		// ryml uses the result unchecked; its own default reports the failure instead of returning null
		void* ptr = Candle::Memory::Allocate(size);
		if (!ptr)
			throw std::bad_alloc();
		return ptr;
	}

	void FreeYaml(void* ptr, size_t /*size*/, void* /*userData*/)
	{
		Candle::Memory::Free(ptr);
	}

}

namespace Candle::Memory {

	void InstallYamlAllocator()
	{
		ryml::Callbacks callbacks;
		callbacks.set_allocate(AllocateYaml).set_free(FreeYaml);
		ryml::set_callbacks(callbacks);
	}

}
