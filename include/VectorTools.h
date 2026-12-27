// Small vector helpers of the scene loader.
// File name: inferred. They are apart from VectorMath.h because only 0x4b9250 is known to expand them.
#ifndef VECTOR_TOOLS_H
#define VECTOR_TOOLS_H

#include "VectorMath.h"

// name: inferred - the part of a vector along the surface with this normal, expanded three times in 0x46b370
inline Vector3 GetAlong(Vector3 v, Vector3 normal) { return v - normal * v.Dot(normal); }

// name: inferred - expanded three times in 0x4b9250
inline void Normalize(Vector3 &v)
{
	v *= 1.0f / v.Length();
}

// name: inferred - vector at right angles to both
// The original has inline assembly here. The order of the sums is that of its instructions
// port: the same with the other order of the sum, see DotLastX
inline void NormalizeLastX(Vector3 &v)
{
	v *= 1.0f / sqrtf(v.LengthSquaredLastX());
}

inline void NormalizeLastY(Vector3 &v)
{
	v *= 1.0f / sqrtf(v.LengthSquaredLastY());
}

__forceinline void SetCross(Vector3 &result, const Vector3 &a, const Vector3 &b)
{
	float x = a.y * b.z - a.z * b.y;
	float y = a.z * b.x - a.x * b.z;
	float z = a.x * b.y - a.y * b.x;
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - adds the vector at right angles to both, the torque of a force
// evidence: inline assembly - the same instructions in the same registers, always expanded: 7 places in 5 functions, 0x00418510 and 0x00419b80 among them
__forceinline void AddCross(Vector3 &result, const Vector3 &a, const Vector3 &b)
{
	float x = a.y * b.z - a.z * b.y;
	float y = a.z * b.x - a.x * b.z;
	float z = a.x * b.y - a.y * b.x;
	result.x += x;
	result.y += y;
	result.z += z;
}

// name: inferred - takes the vector at right angles to both away, as the macro dCROSS of ODE 0.5 does with the operator -=
// evidence: inline assembly - the same instructions in the same registers: 0x004aba80 and 0x004b60d0
__forceinline void SubtractCross(Vector3 &result, const Vector3 &a, const Vector3 &b)
{
	// port: the same sums in the same order as the assembly
	float x = a.y * b.z - a.z * b.y;
	float y = a.z * b.x - a.x * b.z;
	float z = a.x * b.y - a.y * b.x;
	result.x -= x;
	result.y -= y;
	result.z -= z;
}

// name: inferred - moves a point into the space of the matrix, also in place (0x485cb0)
// The original has inline assembly here. The order of the sums is that of its instructions
__forceinline void TransformPoint(Vector3 &result, const Vector3 &v, const Matrix &matrix)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0] + matrix.m[3][0];
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1] + matrix.m[3][1];
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2] + matrix.m[3][2];
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - turns a point by the matrix and adds a vector of its own instead of the place in the matrix
// evidence: inline assembly - the same instructions in the same registers, four pointers go through the frame, the last one in ebx: 0x0046b370, 0x0046ca80 and 0x00481850
__forceinline void TransformPoint(Vector3 &result, const Vector3 &v, const Matrix &matrix, const Vector3 &shift)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0] + shift.x;
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1] + shift.y;
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2] + shift.z;
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - the same for one point in place, a form of its own with two pointers
// The original has inline assembly here. The order of the sums is that of its instructions
__forceinline void TransformPoint(Vector3 &v, const Matrix &matrix)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0] + matrix.m[3][0];
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1] + matrix.m[3][1];
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2] + matrix.m[3][2];
	v.x = x;
	v.y = y;
	v.z = z;
}

// name: inferred - moves a point into the space of the matrix, also in place (0x485cb0), four floats, the last one stays
// The original has inline assembly here. The order of the sums is that of its instructions
__forceinline void TransformPoint(Vector4 &result, const Vector4 &v, const Matrix &matrix)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0] + matrix.m[3][0];
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1] + matrix.m[3][1];
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2] + matrix.m[3][2];
	result.x = x;
	result.y = y;
	result.z = z;
}

Vector3 Refract(Vector3 normal, Vector3 direction, float index);	// 0x004bafa0

// name: inferred - turns a vector without moving it, also in place (0x480dc0), four floats, the last one stays
// The original has inline assembly here: 50 places in 21 functions. The order of the sums is that of its instructions
__forceinline void Rotate(Vector4 &result, const Vector4 &v, const Matrix &matrix)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0];
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1];
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2];
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - turns a vector without moving it, also in place (0x480dc0)
// The original has inline assembly here: 50 places in 21 functions. The order of the sums is that of its instructions
__forceinline void Rotate(Vector3 &result, const Vector3 &v, const Matrix &matrix)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0];
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1];
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2];
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - the same for one vector in place, a form of its own with two pointers
// evidence: inline assembly - the same instructions in the same registers, read and written through eax: 5 places in 5 functions, 0x00480dc0 and 0x0042c740 among them
__forceinline void Rotate(Vector3 &v, const Matrix &matrix)
{
	// port: the same sums in the same order as the assembly
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[1][0] + v.z * matrix.m[2][0];
	float y = v.x * matrix.m[0][1] + v.y * matrix.m[1][1] + v.z * matrix.m[2][1];
	float z = v.x * matrix.m[0][2] + v.y * matrix.m[1][2] + v.z * matrix.m[2][2];
	v.x = x;
	v.y = y;
	v.z = z;
}

// name: inferred - the other way round, from the world into the body, four floats, the last one stays
// The original has inline assembly here. The order of the sums is that of its instructions
__forceinline void RotateInverse(Vector4 &result, const Matrix &matrix, const Vector4 &v)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[0][1] + v.z * matrix.m[0][2];
	float y = v.x * matrix.m[1][0] + v.y * matrix.m[1][1] + v.z * matrix.m[1][2];
	float z = v.x * matrix.m[2][0] + v.y * matrix.m[2][1] + v.z * matrix.m[2][2];
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - the other way round, from the world into the body
// The original has inline assembly here. The order of the sums is that of its instructions
__forceinline void RotateInverse(Vector3 &result, const Matrix &matrix, const Vector3 &v)
{
	float x = v.x * matrix.m[0][0] + v.y * matrix.m[0][1] + v.z * matrix.m[0][2];
	float y = v.x * matrix.m[1][0] + v.y * matrix.m[1][1] + v.z * matrix.m[1][2];
	float z = v.x * matrix.m[2][0] + v.y * matrix.m[2][1] + v.z * matrix.m[2][2];
	result.x = x;
	result.y = y;
	result.z = z;
}

// name: inferred - the largest of three numbers. Expanded in 0x4adb40, 0x4bf450 and 0x4c52e0
// evidence: inline assembly - fcomi and fcmovb, which the compiler does not make for this processor setting, the same eight instructions in 0x004adb40, 0x004bf450 and 0x004c52e0, and the result is stored in the frame and read back at once
__forceinline float GetLargest(float a, float b, float c)
{
	float largest;
	// port: was assembly
	largest = c < b ? b : c;
	if (largest < a)
		largest = a;
	return largest;
}

// name: inferred - clears the three signs in place, expanded three times in 0x4b45e0, where the bits are masked with 0x7fffffff
// port: the same with the other order of the sums, see Vector3::DotLastX
__forceinline void RotateInverseLastX(Vector3 &result, const Matrix &matrix, const Vector3 &v)
{
	float x = v.z * matrix.m[0][2] + v.y * matrix.m[0][1] + v.x * matrix.m[0][0];
	float y = v.z * matrix.m[1][2] + v.y * matrix.m[1][1] + v.x * matrix.m[1][0];
	float z = v.z * matrix.m[2][2] + v.y * matrix.m[2][1] + v.x * matrix.m[2][0];
	result.x = x;
	result.y = y;
	result.z = z;
}

inline void SetAbsolute(Vector3 &v)
{
	*(int *)&v.x &= 0x7fffffff;
	*(int *)&v.y &= 0x7fffffff;
	*(int *)&v.z &= 0x7fffffff;
}

// name: inferred - turns the sign, expanded six times in 0x487940 and three times each in 0x474ea0, 0x40aef0 and 0x4aa010, where the exe has xor with
// 0x80000000. A plain minus gives fchs, which the exe has in 0x487940 as well
inline float Negate(const float &value)
{
	int bits = *(int *)&value ^ 0x80000000;
	return *(float *)&bits;
}

// name: inferred - expanded eight times in 0x4b9250
inline void Scale(Vector4 &color, float factor)
{
	color.x *= factor;
	color.y *= factor;
	color.z *= factor;
	color.w *= factor;
}

#endif
