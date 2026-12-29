// A wheel of the car.
// File name: inferred, see CarWheel in Car.h.
#include <math.h>
#include "Car.h"
#include "FloatToInt.h"
#include "VectorTools.h"

// port: the exe holds 0.5, and the first wheel gets 1 from the copy protection
WheelGrip g_wheelGrip = { 0, 1, 0.5f, 1.0f };	// 0x0068b774

// FUNCTION: FLATOUT 0x00434a30
// name: inferred - constructor. The copy protection holds the values of m_node and m_unkC, the first wheel also asks it for the grip of all tires
CarWheel::CarWheel()
{
	m_node = NULL;
	m_unkC = 0;
	m_name = "tire null obj";
	Reset();
	m_unk170 = 0;
	m_unk144 = 0.3f;
	m_unk188 = Vector3(0.0f, 1.0f, 0.0f);
	m_unk194.Clear();
	m_surface = NULL;
	m_brakeHealth = 1.0f;
	m_unk178 = 1.0f;
}

// FUNCTION: FLATOUT 0x00434c50
// name: inferred - destructor, only the bases have something to free
CarWheel::~CarWheel()
{
}

// FUNCTION: FLATOUT 0x00434cb0
// name: inferred - the node of the tire hangs below the wheel
void CarWheel::SetNode(ObjectNode *node)
{
	m_node = node;
	node->SetParent(this);
	m_node->m_matrix.SetIdentity();
	m_node->m_worldMatrix.SetIdentity();
}

// FUNCTION: FLATOUT 0x00434d80
// name: inferred - turns the tire; a damaged wheel is up to five degrees out of its place
void CarWheel::UpdateNode()
{
	Vector3 axis(0.0f, 0.0f, 1.0f);
	Matrix tilt;
	tilt.SetIdentity();
	tilt.SetFromAxisAngle(axis, (1.0f - m_unk178) * 0.0872664675f);
	Matrix rotation;
	rotation.SetFromAngles(m_angle, 0.0f, 0.0f);
	if (m_node)
		m_node->m_matrix.SetRotationProduct(tilt, rotation);
}

// FUNCTION: FLATOUT 0x00434e50
// name: inferred - see DrivetrainPart::Reset
void CarWheel::Reset()
{
	DrivetrainPart::Reset();
	m_unk158 = 0.0f;
	m_brakeTorque = 0.0f;
	m_unk160 = 0.0f;
	m_unk164 = 0.0f;
	m_unk180 = 0;
	m_angle = 0.0f;
	m_unk170 = 0;
	m_unk194.Clear();
	m_unk1A0.Clear();
	m_unk1AC = 0.0f;
	m_unk1D0 = 1.0f;
	m_unk188 = Vector3(0.0f, 1.0f, 0.0f);
	m_surface = NULL;
	m_unk1B8 = 0.0f;
	m_unk1C0 = 0.0f;
	m_unk1BC = 0.0f;
	m_unk1C4 = 0.0f;
	m_unk1C8 = 0.0f;
	m_unk1CC = 1.0f;
}

// FUNCTION: FLATOUT 0x00434ef0
// name: inferred - see DrivetrainPart::CalculateTorque. Force of the tire on the ground from its slip along and across the wheel, on the body and on the
// drivetrain. The original has inline assembly for the turned vectors and the cross products, written in C++, stays OPEN
void CarWheel::CalculateTorque()
{
	RigidBody &body = m_car->m_body;
	m_unk14C = m_radius;
	m_unk1BC = 0.0f;
	m_unk1C4 = 0.0f;
	m_unk1C8 = 0.0f;
	if (m_unk170 && m_unk180 > 0.01f)
	{
		// speed of the wheel over the ground
		Vector3 place;
		{
			Vector3 localPlace = *(const Vector3 *)m_matrix.m[3];
			localPlace.y -= m_unk14C * 0.5f;
			TransformPoint(place, localPlace, body.m_matrix);
		}
		Vector3 speed;
		GetSpeedAt(speed, body, place);

		// directions along and across the wheel on the ground
		Vector3 axis;
		Rotate(axis, *(const Vector3 *)m_matrix.m[0], body.m_matrix);
		Vector3 ahead;
		Rotate(ahead, *(const Vector3 *)m_matrix.m[2], body.m_matrix);
		Vector3 cross;
		SetCross(cross, axis, m_unk188);
		Vector3 forward;
		float lengthSquared = cross.LengthSquaredLastX();
		if (lengthSquared < 0.0001f)
			forward = ahead;
		else
			forward.SetScaled(cross, 1.0f / sqrtf(lengthSquared));
		SetCross(cross, m_unk188, ahead);
		Vector3 side = cross;
		lengthSquared = cross.LengthSquaredLastX();
		if (lengthSquared < 0.0001f)
			Rotate(side, *(const Vector3 *)m_matrix.m[1], body.m_matrix);
		else
			side.SetScaled(cross, 1.0f / sqrtf(lengthSquared));

		// stiffness and friction of the tire under this load
		const TireDynamics *surface = m_surface;
		float load = m_unk180 * 0.001f;
		float loadSquared = load * load;
		float zStiffness = loadSquared * surface->m_zStiffness[0] + load * surface->m_zStiffness[1];
#ifdef __PSP__
		const float ratio = load / surface->m_xStiffness[1];		// port: the same without cosine and arc tangent
		float xStiffness = 2.0f * ratio / (1.0f + ratio * ratio) * surface->m_xStiffness[0];
#else
		float xStiffness = cosf(2.0f * atanf(load / surface->m_xStiffness[1]) - 1.57079637f) * surface->m_xStiffness[0];
#endif
		float zFriction = load * surface->m_zFriction.y + surface->m_zFriction.x;
		float xFriction = load * surface->m_xFriction.y + surface->m_xFriction.x;
		float stiffnessRatio = zFriction * xStiffness / (xFriction * zStiffness);
		float inverseGrip = 1.0f / (xFriction * m_unk180);

		// slip along the wheel
		float sideSpeed = speed.DotLastY(side);
		float forwardSpeed = speed.DotLastY(forward);
		m_unk164 = sideSpeed;
		m_unk1C8 = sideSpeed;
		float slipSpeed = m_angularVelocity * m_unk14C - forwardSpeed;
		m_unk160 = slipSpeed;
		float rollingSpeed = fabsf(forwardSpeed);
		float relaxation = (rollingSpeed * g_unk6B0458) * m_unk1B4 * 2.0f;
		if (relaxation >= 1.0f)
			m_unk1C0 = slipSpeed / rollingSpeed;
		else
		{
			float previous = m_unk1C0;
			float slip = ((slipSpeed - rollingSpeed * m_unk1C0) * g_unk6B0458) * m_unk1B4 + m_unk1C0;
			m_unk1C0 = slip;
			if (slipSpeed < 0.0f && slip >= 0.0f)
				m_unk1C0 = slip * -0.3f;
			else if (slipSpeed >= 0.0f && slip < 0.0f)
				m_unk1C0 = slip * -0.3f;
			if (previous * m_unk1C0 < 0.0f)
				m_unk1C0 *= 0.3f;
			if (m_unk1C0 > 50.0f)
				m_unk1C0 = 50.0f;
			else if (m_unk1C0 < -20.0f)
				m_unk1C0 = -20.0f;
		}
		m_unk1CC = relaxation;
		m_unk1C4 = slipSpeed;
		float zSlip = zStiffness * m_unk1C0 / (zFriction * m_unk180);

		// slip across the wheel
		float sideRate = m_unk1B0;
		if (relaxation < 1.0f)
			sideRate *= 40.0f - relaxation * 39.0f;
		float tangent = (sideSpeed - rollingSpeed * m_unk1B8) * sideRate * g_unk6B0458 + m_unk1B8;
		m_unk1B8 = tangent;
		float slipAngle = atanf(tangent);
		m_unk1BC = slipAngle;

		// both together give the part of the friction that is used
		float xSlip = inverseGrip * tangent * xStiffness;
		float totalSlip = sqrtf(xSlip * xSlip + zSlip * zSlip);
		m_unk16C = totalSlip;
		float balance;
		if (totalSlip > 6.28318548f)
			balance = 1.0f;
		else
		{
			float half = stiffnessRatio * 0.5f;
			balance = (half + 0.5f) - (0.5f - half) * cosf(totalSlip * 0.5f);
		}
		float u = totalSlip * 0.714f;
		float grip = cosf(atanf(1.2f * u - atanf(u) * 0.2f) * 1.4f - 1.57079637f) * g_wheelGrip.m_grip;
		float length = sqrtf(balance * balance * tangent * tangent + m_unk1C0 * m_unk1C0);
		if (length < 0.001f)
			length = 0.001f;
		float zForce = (m_unk1C0 / length) * grip;
		float rest = grip * grip - zForce * zForce;
		float xForce;
		if (IsNegative(rest))
			xForce = 0.0f;
		else
			xForce = sqrtf(rest);
		if (slipAngle >= 0.0f)
			xForce = -xForce;
		zForce = zForce * m_unk180 * zFriction;
		xForce = xForce * m_unk180 * xFriction;
		xForce += m_inverseRadius * 0.0f;	// evidence: the exe multiplies with 0 and adds the product, as for a camber that is always 0

		// torque of the resistance
#ifdef __PSP__
		m_unk1A0.z = fabsf(tangent * xForce) / sqrtf(1.0f + tangent * tangent) * surface->m_inducedDragCoeff;		// port: the same without a cosine
#else
		m_unk1A0.z = fabsf(cosf(slipAngle - 1.57079637f) * xForce) * surface->m_inducedDragCoeff;
#endif
		if (IsNegative(m_angularVelocity))
			m_unk1A0.z = -m_unk1A0.z;
		m_unk1A0.x = 0.0f;
		m_unk1A0.y = 0.0f;
		m_unk1A0.z += ((1.0f - m_unk178) * (9.81f * 0.002f) + 9.81f * 0.001f) * m_mass * m_angularVelocity;

		// a slow wheel is held against creeping
		if (fabsf(sideSpeed) <= 0.15f)
			xForce += sqrtf(sideRate * m_unk180 * xStiffness * (1.0f / 9.81f)) * sideSpeed * -0.3f;
		if (rollingSpeed <= 0.15f)
			zForce += sqrtf(m_unk180 * zStiffness * m_unk1B4 * (1.0f / 9.81f)) * forwardSpeed * -0.3f;
		m_unk194 = Vector3(xForce, 0.0f, zForce);
		Vector3 force(side.x * xForce + forward.x * zForce, side.y * xForce + forward.y * zForce, side.z * xForce + forward.z * zForce);
		AddForceAt(body, force, place);

		m_unk1AC = m_unk180 * surface->m_rollingResistance;
		float limit = (slipSpeed * m_inertia) * g_unk6B0454 * m_inverseRadius;
		m_unk38 = -(zForce * m_unk14C);
		if (fabsf(m_unk38) > fabsf(limit) && DrivetrainPart::m_parent)
			m_unk38 = -limit;
	}
	else
	{
		m_unk1AC = 0.0f;
		m_unk1C0 = 0.0f;
		m_unk194.Clear();
		m_unk1A0.Clear();
		m_unk1B8 = 0.0f;
		m_unk38 = 0.0f;
		m_unk1CC = 1.0f;
		m_unk1A0.z += ((1.0f - m_unk178) * (9.81f * 0.1f) + 9.81f * 0.001f) * m_mass * m_angularVelocity;
	}
	m_unk3C = -(m_unk1A0.z * m_unk14C);
	if (!(m_unk170 && m_unk180 > 0.01f) && NEEDS_SCALE(m_angularVelocity))	// port: see Differential::CalculateAcceleration
	{
		float drag = ((1.0f - m_unk178) * (9.81f * 0.1f) + 9.81f * 0.001f) * m_mass * (m_angularVelocity * SCALE_UP);
		m_unk1A0.z = drag * SCALE_DOWN;
		m_unk3C = -(drag * m_unk14C) * SCALE_DOWN;
	}
	float resistance = m_unk14C * m_unk1AC + m_brakeTorque;
	if (m_angularVelocity < 0.0f)
		m_unk3C += resistance;
	else
		m_unk3C -= resistance;
}

// FUNCTION: FLATOUT 0x00435ab0
// name: inferred - speed and angle after the time; a wheel that would turn the other way stops first
void CarWheel::Process(float time)
{
	float previous = m_angularVelocity;
	Differential *differential = (Differential *)DrivetrainPart::m_parent;
	if (differential)
	{
		int side = m_index & 1;
		if (!(differential->m_unk44 & (1 << side)))
		{
			float velocity = time * differential->m_wheelAcceleration[side] + m_angularVelocity;
			m_angularVelocity = velocity;
			if (NEEDS_SCALE(velocity))	// port: see Differential::CalculateAcceleration
			{
				velocity = time * (differential->m_wheelAcceleration[side] * SCALE_UP) + previous * SCALE_UP;
				m_angularVelocity = velocity * SCALE_DOWN;
			}
			if ((previous > 0.0f && velocity < 0.0f) || (previous < 0.0f && velocity > 0.0f))
			{
				if (differential->m_unk48)
					differential->m_unk44 |= 1 << side;
				m_angularVelocity = 0.0f;
			}
		}
	}
	else
	{
		float scale = time * m_invInertia;
		m_angularVelocity += scale * m_unk38;
		float friction = fabsf(m_unk3C) * scale;
		if (NEEDS_SCALE(m_angularVelocity))	// port: see Differential::CalculateAcceleration
		{
			m_angularVelocity = (scale * (m_unk38 * SCALE_UP) + previous * SCALE_UP) * SCALE_DOWN;
			float velocity = m_angularVelocity * SCALE_UP;
			friction = fabsf(m_unk3C) * SCALE_UP * scale;
			if (friction > fabsf(velocity))
				m_angularVelocity = 0.0f;
			else if (velocity < 0.0f)
				m_angularVelocity = (velocity + friction) * SCALE_DOWN;
			else
				m_angularVelocity = (velocity - friction) * SCALE_DOWN;
		}
		else if (friction > fabsf(m_angularVelocity))
			m_angularVelocity = 0.0f;
		else if (m_angularVelocity < 0.0f)
			m_angularVelocity += friction;
		else
			m_angularVelocity -= friction;
		if (previous >= 0.0f && m_angularVelocity < 0.0f)
		{
			m_angularVelocity = -0.0001f;
			m_unk1C0 = 0.0f;
		}
		else if (previous <= 0.0f && m_angularVelocity > 0.0f)
		{
			m_angularVelocity = 0.0001f;
			m_unk1C0 = 0.0f;
		}
	}
	m_angle += time * m_angularVelocity;
	while (m_angle > 6.28318548f)
		m_angle -= 6.28318548f;
	while (m_angle < 0.0f)
		m_angle += 6.28318548f;
}
