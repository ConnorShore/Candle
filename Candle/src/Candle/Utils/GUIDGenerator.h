#pragma once

#include <random>

namespace Candle {

	class GUIDGenerator
	{
	public:
		inline static uint64_t Generate()
		{
			static std::random_device rd;
			static std::mt19937_64 gen(rd());
			static std::uniform_int_distribution<uint64_t> dis;
			return dis(gen);
		}
	};

}