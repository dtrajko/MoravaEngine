#pragma once

// GLM's matrix multiplications for the fast Debug build (MORAVA_FAST_DEBUG in CMakeLists.txt; included by
// PrecompiledHeader.h, only in Visual Studio's Debug). GLM's own are templates of many small functions: without
// optimization one mat4 * mat4 took about 680 ns, these about 60, and a scene multiplies tens of thousands in a frame.
//
// How they are chosen: for the same arguments C++ takes an ordinary function before a template, so every mat4 * mat4 and
// mat4 * vec4 in the engine's sources calls these, with no change there. #pragma optimize works on ordinary functions
// only (it does nothing for templates), which is why they are written out here. Release uses GLM's.

#include <glm/glm.hpp>
#include <xmmintrin.h>

#pragma runtime_checks("", off)
#pragma optimize("gt", on)

namespace glm
{
	inline mat4 operator*(const mat4& a, const mat4& b)
	{
		const __m128 a0 = _mm_loadu_ps(&a[0].x), a1 = _mm_loadu_ps(&a[1].x), a2 = _mm_loadu_ps(&a[2].x), a3 = _mm_loadu_ps(&a[3].x);
		mat4 result;
		const float* from = &b[0].x;
		float* to = &result[0].x;
		for (int column = 0; column < 16; column += 4)
		{
			__m128 sum = _mm_mul_ps(a0, _mm_set1_ps(from[column]));
			sum = _mm_add_ps(sum, _mm_mul_ps(a1, _mm_set1_ps(from[column + 1])));
			sum = _mm_add_ps(sum, _mm_mul_ps(a2, _mm_set1_ps(from[column + 2])));
			sum = _mm_add_ps(sum, _mm_mul_ps(a3, _mm_set1_ps(from[column + 3])));
			_mm_storeu_ps(to + column, sum);
		}
		return result;
	}

	inline vec4 operator*(const mat4& m, const vec4& v)
	{
		const __m128 xy = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(&m[0].x), _mm_set1_ps(v.x)), _mm_mul_ps(_mm_loadu_ps(&m[1].x), _mm_set1_ps(v.y)));
		const __m128 zw = _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(&m[2].x), _mm_set1_ps(v.z)), _mm_mul_ps(_mm_loadu_ps(&m[3].x), _mm_set1_ps(v.w)));
		vec4 result;
		_mm_storeu_ps(&result.x, _mm_add_ps(xy, zw));
		return result;
	}
}

#pragma optimize("", on)
#pragma runtime_checks("", restore)
