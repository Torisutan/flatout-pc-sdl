// File name: inferred (functions 0x5010d0..0x5028e8).
#include <math.h>
#include "VectorMath.h"
#include "VectorTools.h"

unsigned int g_oldFloatingPointMode;
int g_hasOldFloatingPointMode;

int g_nextAxis[3] = { 1, 2, 0 };

// FUNCTION: FLATOUT 0x005010d0
// name: inferred - barycentric coordinates of the point, both not negative and their sum not above 1
bool IsPointInTriangle(const Vector3 &a, const Vector3 &b, const Vector3 &c, const Vector3 &point)
{
	Vector3 v0 = b - a;
	Vector3 v1 = c - a;
	Vector3 v2 = point - a;
	float dot01 = v0.DotLastY(v1);
	float dot11 = v1.Dot(v1);
	float dot02 = v0.Dot(v2);
	float dot12 = v1.Dot(v2);
	float u = dot11 * dot02 - dot01 * dot12;
	if (u < 0.0f)
		return false;
	float dot00 = v0.DotLastY(v0);
	float v = dot00 * dot12 - dot01 * dot02;
	if (v < 0.0f)
		return false;
	if (u + v <= dot00 * dot11 - dot01 * dot01)
		return true;
	return false;
}

// FUNCTION: FLATOUT 0x00501b90
// name: inferred - masks all exceptions of the FPU, single precision, rounds to the nearest; the first call keeps the old setting, which it returns
// evidence: inline assembly - the control word is changed in three steps of 16 bits that the compiler would join, and loaded with fldcw, for which /QIfist leaves it no use
unsigned short SetFloatingPointMode()
{
	// port: _control87 in place of the assembly
	unsigned int old = _control87(0, 0);
	if ((old & _MCW_PC) != _PC_24 || (old & _MCW_EM) != _MCW_EM || (old & _MCW_RC) != _RC_NEAR)
		_control87(_PC_24 | _MCW_EM | _RC_NEAR, _MCW_PC | _MCW_EM | _MCW_RC);
	if (!g_hasOldFloatingPointMode)
	{
		g_oldFloatingPointMode = old;
		g_hasOldFloatingPointMode = 1;
	}
	return (unsigned short)old;
}

// FUNCTION: FLATOUT 0x00501bf0
// name: inferred - rotation matrix of a unit quaternion, keeps the translation
void Matrix::SetFromQuaternion(const Quaternion &q)
{
	m[3][3] = 1.0f;
	float x2 = q.x + q.x;
	float y2 = q.y + q.y;
	float z2 = q.z + q.z;
	float wx = x2 * q.w;
	float wy = y2 * q.w;
	float wz = z2 * q.w;
	float xx = x2 * q.x;
	float xy = y2 * q.x;
	float xz = z2 * q.x;
	float yy = y2 * q.y;
	float yz = z2 * q.y;
	float zz = z2 * q.z;
	m[0][0] = 1.0f - yy - zz;
	m[0][1] = xy + wz;
	m[0][2] = xz - wy;
	m[0][3] = 0.0f;
	m[1][0] = xy - wz;
	m[1][1] = 1.0f - xx - zz;
	m[1][2] = yz + wx;
	m[1][3] = 0.0f;
	m[2][0] = xz + wy;
	m[2][1] = yz - wx;
	m[2][2] = 1.0f - xx - yy;
	m[2][3] = 0.0f;
}

// FUNCTION: FLATOUT 0x00501cd0
// name: inferred - full product with all four columns
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
Matrix &Matrix::operator*=(const Matrix &other)
{
#ifdef __PSP__
	// port: the same sums, but the other matrix is only read once
	if (this != &other)
	{
		const float a0 = other.m[0][0], a1 = other.m[0][1], a2 = other.m[0][2], a3 = other.m[0][3], b0 = other.m[1][0], b1 = other.m[1][1], b2 = other.m[1][2], b3 = other.m[1][3];
		const float c0 = other.m[2][0], c1 = other.m[2][1], c2 = other.m[2][2], c3 = other.m[2][3], d0 = other.m[3][0], d1 = other.m[3][1], d2 = other.m[3][2], d3 = other.m[3][3];
		for (float *row = m[0], *end = row + 16; row != end; row += 4)
		{
			const float x = row[0], y = row[1], z = row[2], w = row[3];
			row[0] = x * a0 + y * b0 + z * c0 + w * d0;
			row[1] = x * a1 + y * b1 + z * c1 + w * d1;
			row[2] = x * a2 + y * b2 + z * c2 + w * d2;
			row[3] = x * a3 + y * b3 + z * c3 + w * d3;
		}
		return *this;
	}
#endif
	for (int i = 0; i < 4; i++)
	{
		float x = m[i][0], y = m[i][1], z = m[i][2], w = m[i][3];
		float r0 = x * other.m[0][0] + y * other.m[1][0] + z * other.m[2][0] + w * other.m[3][0];
		float r1 = x * other.m[0][1] + y * other.m[1][1] + z * other.m[2][1] + w * other.m[3][1];
		float r2 = x * other.m[0][2] + y * other.m[1][2] + z * other.m[2][2] + w * other.m[3][2];
		float r3 = x * other.m[0][3] + y * other.m[1][3] + z * other.m[2][3] + w * other.m[3][3];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
		m[i][3] = r3;
	}
	return *this;
}

// FUNCTION: FLATOUT 0x00501d80
// name: inferred - general inverse of an affine matrix with the determinant of its 3x3 part, the fourth column is copied
void Matrix::SetInverse(const Matrix &source)
{
	const float (*s)[4] = source.m;
	float inv = 1.0f / source.GetDeterminant();
	m[0][0] = (s[1][1] * s[2][2] - s[1][2] * s[2][1]) * inv;
	m[0][1] = (s[0][2] * s[2][1] - s[0][1] * s[2][2]) * inv;
	m[0][2] = (s[0][1] * s[1][2] - s[0][2] * s[1][1]) * inv;
	m[0][3] = s[0][3];
	m[1][0] = (s[1][2] * s[2][0] - s[1][0] * s[2][2]) * inv;
	m[1][1] = (s[0][0] * s[2][2] - s[0][2] * s[2][0]) * inv;
	m[1][2] = (s[0][2] * s[1][0] - s[0][0] * s[1][2]) * inv;
	m[1][3] = s[1][3];
	m[2][0] = (s[1][0] * s[2][1] - s[1][1] * s[2][0]) * inv;
	m[2][1] = (s[0][1] * s[2][0] - s[0][0] * s[2][1]) * inv;
	m[2][2] = (s[0][0] * s[1][1] - s[0][1] * s[1][0]) * inv;
	m[2][3] = s[2][3];
	m[3][0] = -(s[3][0] * m[0][0] + s[3][2] * m[2][0] + s[3][1] * m[1][0]);
	m[3][1] = -(s[3][0] * m[0][1] + s[3][2] * m[2][1] + s[3][1] * m[1][1]);
	m[3][2] = -(s[3][0] * m[0][2] + s[3][2] * m[2][2] + s[3][1] * m[1][2]);
	m[3][3] = s[3][3];
}

// FUNCTION: FLATOUT 0x00501f00
// name: inferred - the first axis keeps its direction, the second one is turned until it stands at right angles, the third one is made from both.
void Matrix::Orthonormalize()
{
	Normalize(*(Vector3 *)m[0]);
	*(Vector3 *)m[1] -= *(Vector3 *)m[0] * ((Vector3 *)m[0])->Dot(*(Vector3 *)m[1]);
	Normalize(*(Vector3 *)m[1]);
	SetCross(*(Vector3 *)m[2], *(Vector3 *)m[0], *(Vector3 *)m[1]);
}

// FUNCTION: FLATOUT 0x00502030
// name: inferred - rotation about the first axis
// evidence: zeros and ones as integers like in Matrix::SetIdentity, 0x4150f0 stores those of both expanded copies from registers
void Matrix::SetRotationX(float angle)
{
	float s = sinf(angle);
	float c = cosf(angle);
	bits[0][0] = 0x3F800000;
	bits[0][1] = 0;
	bits[0][2] = 0;
	bits[0][3] = 0;
	bits[1][0] = 0;
	m[1][1] = c;
	m[1][2] = s;
	bits[1][3] = 0;
	bits[2][0] = 0;
	m[2][1] = -s;
	m[2][2] = c;
	bits[2][3] = 0;
	bits[3][0] = 0;
	bits[3][1] = 0;
	bits[3][2] = 0;
	bits[3][3] = 0x3F800000;
}

// FUNCTION: FLATOUT 0x00502080
// name: inferred - rotation about the second axis
void Matrix::SetRotationY(float angle)
{
	float s = sinf(angle);
	float c = cosf(angle);
	m[0][0] = c;
	bits[0][1] = 0;
	m[0][2] = -s;
	bits[0][3] = 0;
	bits[1][0] = 0;
	bits[1][1] = 0x3F800000;
	bits[1][2] = 0;
	bits[1][3] = 0;
	m[2][0] = s;
	bits[2][1] = 0;
	m[2][2] = c;
	bits[2][3] = 0;
	bits[3][0] = 0;
	bits[3][1] = 0;
	bits[3][2] = 0;
	bits[3][3] = 0x3F800000;
}

// FUNCTION: FLATOUT 0x005020d0
// name: inferred - product of the rotations about the three axes, first axis first
void Matrix::SetFromAngles(float x, float y, float z)
{
	// port: Extended, as the products take them from the registers of the x87, only cy is stored in between
	Extended sx = sinf(x);
	Extended cx = cosf(x);
	Extended sy = sinf(y);
	float cy = cosf(y);
	Extended cz = cosf(z);
	Extended sz = sinf(z);
	float sxsy = sx * sy;
	float cxsy = cx * sy;
	m[0][0] = cy * cz;
	m[0][1] = cy * sz;
	m[0][2] = -sy;
	m[0][3] = 0.0f;
	m[1][0] = sxsy * cz - cx * sz;
	m[1][1] = sxsy * sz + cx * cz;
	m[1][2] = sx * cy;
	m[1][3] = 0.0f;
	m[2][0] = cxsy * cz + sx * sz;
	m[2][1] = cxsy * sz - sx * cz;
	m[2][2] = cx * cy;
	m[2][3] = 0.0f;
	m[3][0] = 0.0f;
	m[3][1] = 0.0f;
	m[3][2] = 0.0f;
	m[3][3] = 1.0f;
}

// FUNCTION: FLATOUT 0x00502190
// name: inferred - rotation by an angle about a unit axis, the opposite direction of SetRotationX for the first axis
void Matrix::SetFromAxisAngle(const Vector3 &axis, float angle)
{
	m[3][3] = 1.0f;
	Extended s = sinf(angle);	// port: Extended, see SetFromAngles
	Extended c = cosf(angle);
	float t = 1.0f - c;
	float tx = t * axis.x;
	float tz = t * axis.z;
	float sx = s * axis.x;
	float sy = s * axis.y;
	float sz = s * axis.z;
	m[0][0] = tx * axis.x + c;
	m[0][2] = tx * axis.z + sy;
	m[0][1] = tx * axis.y - sz;
	m[1][0] = tx * axis.y + sz;
	m[2][0] = tz * axis.x - sy;
	m[2][2] = tz * axis.z + c;
	m[1][2] = tz * axis.y - sx;
	m[2][1] = tz * axis.y + sx;
	m[1][1] = axis.y * axis.y * t + c;
	m[0][3] = 0.0f;
	m[1][3] = 0.0f;
	m[2][3] = 0.0f;
	m[3][0] = 0.0f;
	m[3][1] = 0.0f;
	m[3][2] = 0.0f;
}

// FUNCTION: FLATOUT 0x00502250
// name: inferred - a times the inverse of b, where b only turns and moves
void Matrix::SetRelative(const Matrix &a, const Matrix &b)
{
	Matrix inverse;
	inverse.SetInverseColumn(0, b, 2);
	inverse.SetInverseColumn(1, b, 1);
	inverse.SetInverseColumn(2, b, 0);
	inverse.SetLastColumn();
	SetProduct(a, inverse);
}

// FUNCTION: FLATOUT 0x00502320
// name: inferred - a times b with the last column too
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::SetFullProduct(const Matrix &a, const Matrix &b)
{
	for (int i = 0; i < 4; i++)
	{
		float x = a.m[i][0], y = a.m[i][1], z = a.m[i][2], w = a.m[i][3];
		float r0 = x * b.m[0][0] + y * b.m[1][0] + z * b.m[2][0] + w * b.m[3][0];
		float r1 = x * b.m[0][1] + y * b.m[1][1] + z * b.m[2][1] + w * b.m[3][1];
		float r2 = x * b.m[0][2] + y * b.m[1][2] + z * b.m[2][2] + w * b.m[3][2];
		float r3 = x * b.m[0][3] + y * b.m[1][3] + z * b.m[2][3] + w * b.m[3][3];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
		m[i][3] = r3;
	}
}

// FUNCTION: FLATOUT 0x005023e0
// name: inferred - this times the other matrix, the last column stays
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::Multiply(const Matrix &other)
{
	for (int i = 0; i < 4; i++)
	{
		float x = m[i][0], y = m[i][1], z = m[i][2];
		float r0 = x * other.m[0][0] + y * other.m[1][0] + z * other.m[2][0];
		float r1 = x * other.m[0][1] + y * other.m[1][1] + z * other.m[2][1];
		float r2 = x * other.m[0][2] + y * other.m[1][2] + z * other.m[2][2];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
	}
	m[3][0] += other.m[3][0];
	m[3][1] += other.m[3][1];
	m[3][2] += other.m[3][2];
}

// FUNCTION: FLATOUT 0x00502470
// name: inferred - product of two matrices with rotation and position
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::SetProduct(const Matrix &a, const Matrix &b)
{
#ifdef __PSP__
	// port: as above
	if (this != &b)
	{
		const float a0 = b.m[0][0], a1 = b.m[0][1], a2 = b.m[0][2], b0 = b.m[1][0], b1 = b.m[1][1], b2 = b.m[1][2], c0 = b.m[2][0], c1 = b.m[2][1], c2 = b.m[2][2];
		const float *from = a.m[0];
		for (float *row = m[0], *end = row + 16; row != end; row += 4, from += 4)
		{
			const float x = from[0], y = from[1], z = from[2];
			row[0] = x * a0 + y * b0 + z * c0;
			row[1] = x * a1 + y * b1 + z * c1;
			row[2] = x * a2 + y * b2 + z * c2;
			row[3] = 0.0f;
		}
		m[3][0] += b.m[3][0];
		m[3][1] += b.m[3][1];
		m[3][2] += b.m[3][2];
		m[3][3] = 1.0f;
		return;
	}
#endif
	for (int i = 0; i < 4; i++)
	{
		float x = a.m[i][0], y = a.m[i][1], z = a.m[i][2];
		float r0 = x * b.m[0][0] + y * b.m[1][0] + z * b.m[2][0];
		float r1 = x * b.m[0][1] + y * b.m[1][1] + z * b.m[2][1];
		float r2 = x * b.m[0][2] + y * b.m[1][2] + z * b.m[2][2];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
		m[i][3] = 0.0f;
	}
	m[3][0] += b.m[3][0];
	m[3][1] += b.m[3][1];
	m[3][2] += b.m[3][2];
	m[3][3] = 1.0f;
}

// FUNCTION: FLATOUT 0x00502510
// name: inferred - the same for the part that turns
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::MultiplyRotation(const Matrix &other)
{
	for (int i = 0; i < 3; i++)
	{
		float x = m[i][0], y = m[i][1], z = m[i][2];
		float r0 = x * other.m[0][0] + y * other.m[1][0] + z * other.m[2][0];
		float r1 = x * other.m[0][1] + y * other.m[1][1] + z * other.m[2][1];
		float r2 = x * other.m[0][2] + y * other.m[1][2] + z * other.m[2][2];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
	}
}

// FUNCTION: FLATOUT 0x00502580
// name: inferred - the same for the rotation only
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::SetRotationProduct(const Matrix &a, const Matrix &b)
{
	for (int i = 0; i < 3; i++)
	{
		float x = a.m[i][0], y = a.m[i][1], z = a.m[i][2];
		float r0 = x * b.m[0][0] + y * b.m[1][0] + z * b.m[2][0];
		float r1 = x * b.m[0][1] + y * b.m[1][1] + z * b.m[2][1];
		float r2 = x * b.m[0][2] + y * b.m[1][2] + z * b.m[2][2];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
		m[i][3] = 0.0f;
	}
}

// FUNCTION: FLATOUT 0x00502600
// name: inferred - a times b turned round, only the part that turns
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::SetProductTransposed(const Matrix &a, const Matrix &b)
{
	for (int i = 0; i < 3; i++)
	{
		float x = a.m[i][0], y = a.m[i][1], z = a.m[i][2];
		float r0 = x * b.m[0][0] + y * b.m[0][1] + z * b.m[0][2];
		float r1 = x * b.m[1][0] + y * b.m[1][1] + z * b.m[1][2];
		float r2 = x * b.m[2][0] + y * b.m[2][1] + z * b.m[2][2];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
		m[i][3] = 0.0f;
	}
}

// FUNCTION: FLATOUT 0x00502680
// name: inferred - the same with the first one turned round
// The original has inline assembly here. The order of the sums is that of its instructions, and a row is stored before the next one is read
void Matrix::SetTransposedProduct(const Matrix &a, const Matrix &b)
{
	for (int i = 0; i < 3; i++)
	{
		float x = a.m[0][i], y = a.m[1][i], z = a.m[2][i];
		float r0 = x * b.m[0][0] + y * b.m[1][0] + z * b.m[2][0];
		float r1 = x * b.m[0][1] + y * b.m[1][1] + z * b.m[2][1];
		float r2 = x * b.m[0][2] + y * b.m[1][2] + z * b.m[2][2];
		m[i][0] = r0;
		m[i][1] = r1;
		m[i][2] = r2;
		m[i][3] = 0.0f;
	}
}

// FUNCTION: FLATOUT 0x00502700
// name: inferred - quaternion of the rotation part, from the trace or the largest diagonal element
void Matrix::GetRotation(Quaternion &q) const
{
	float trace = m[0][0] + m[1][1] + m[2][2];
	if (trace > 0.0f)
	{
		float s = sqrtf(trace + 1.0f);
		q.w = s * 0.5f;
		s = 0.5f / s;
		q.x = (m[1][2] - m[2][1]) * s;
		q.y = (m[2][0] - m[0][2]) * s;
		q.z = (m[0][1] - m[1][0]) * s;
	}
	else
	{
		int i = 0;
		if (m[1][1] > m[0][0])
			i = 1;
		if (m[2][2] > m[i][i])
			i = 2;
		int j = g_nextAxis[i];
		int k = g_nextAxis[j];
		float s = sqrtf(m[i][i] - m[j][j] - m[k][k] + 1.0f);
		if (s < 0.0001f)
		{
			q.x = 0.0f;
			q.y = 0.0f;
			q.z = 0.0f;
			q.w = 1.0f;
			return;
		}
		float *v = &q.x;
		v[i] = s * 0.5f;
		s = 0.5f / s;
		q.w = (m[j][k] - m[k][j]) * s;
		v[j] = (m[i][j] + m[j][i]) * s;
		v[k] = (m[i][k] + m[k][i]) * s;
	}
}

// FUNCTION: FLATOUT 0x00502830
// name: inferred - two unit vectors that span the plane of a normal, same steps as dPlaneSpace of ODE
void GetPlaneSpace(const Vector3 &normal, Vector3 &p, Vector3 &q)
{
	if (fabsf(normal.z) > 0.70710678f)
	{
		float a = normal.y * normal.y + normal.z * normal.z;
		float k = 1.0f / sqrtf(a);
		p.x = 0.0f;
		p.y = -normal.z * k;
		p.z = normal.y * k;
		q.x = a * k;
		q.y = -normal.x * p.z;
		q.z = normal.x * p.y;
	}
	else
	{
		float a = normal.x * normal.x + normal.y * normal.y;
		float k = 1.0f / sqrtf(a);
		p.x = -normal.y * k;
		p.y = normal.x * k;
		p.z = 0.0f;
		q.x = -normal.z * p.y;
		q.y = normal.z * p.x;
		q.z = a * k;
	}
}
