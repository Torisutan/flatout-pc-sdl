// File name: inferred (0x4b6000..0x4b6b62 step the bodies and joints of an island; apart from WorldStep.cpp, whose 0x4b5d40 only matches without the headers of the bodies).
// Contains code from the Open Dynamics Engine, Copyright (c) 2001-2004 Russell L. Smith, see docs/licenses/ODE-BSD.txt
#include <malloc.h>
#include "DynamicObject.h"
#include "IslandStep.h"
#include "VectorTools.h"
#include "WorldStep.h"

// FUNCTION: FLATOUT 0x004b6000
// name: inferred - moments of inertia and their inverse in the directions of the world
// origin: ODE 0.5 ode/src/stepfast.cpp dInternalStepIslandFast, changed: a function of its own, the moments are a vector
void GetWorldInertia(const Vector3 &inertia, const Vector3 &inverseInertia, const Matrix &matrix, Matrix &world, Matrix &inverseWorld)
{
	Matrix scaled;
	ScaleRow(scaled.m[0], matrix.m[0], inertia.x);
	ScaleRow(scaled.m[1], matrix.m[1], inertia.y);
	ScaleRow(scaled.m[2], matrix.m[2], inertia.z);
	world.SetTransposedProduct(matrix, scaled);
	ScaleRow(scaled.m[0], matrix.m[0], inverseInertia.x);
	ScaleRow(scaled.m[1], matrix.m[1], inverseInertia.y);
	ScaleRow(scaled.m[2], matrix.m[2], inverseInertia.z);
	inverseWorld.SetTransposedProduct(matrix, scaled);
}

// FUNCTION: FLATOUT 0x004b6190
// name: inferred - rows of a joint times the inverse mass of a body, both pointers stand behind the last row afterwards
// origin: ODE 0.5 ode/src/stepfast.cpp dInternalStepFast (loop that makes JinvM), changed: a function of its own. The original has inline assembly for
// the product with the matrix, stays OPEN
void MultiplyInverseMass(Vector4 *&result, const Vector4 *&J, int rows, float inverseMass, const Matrix &inverseInertia)
{
	for (int i = rows - 1; i >= 0; i--)
	{
		result[0].x = inverseMass * J[0].x;
		result[0].y = inverseMass * J[0].y;
		result[0].z = inverseMass * J[0].z;
		Rotate(result[1], J[1], inverseInertia);
		result[0].w = 0.0f;
		result[1].w = 0.0f;
		J += 2;
		result += 2;
	}
}

// FUNCTION: FLATOUT 0x004b6250
// name: sdk - ODE 0.5 "dInternalStepFast"
// origin: ODE 0.5 ode/src/stepfast.cpp dInternalStepFast, changed: a member, the joint writes its rows here, the limits of the rows may depend on each
// other, a joint with limits breaks when the force or the torque is larger. The original has inline assembly for the products with the inertia, stays OPEN
void PhysicsWorld::StepJoint(Joint *joint, RigidBody **bodies, Matrix **inverseInertias)
{
	float *memory = (float *)_alloca(360 * sizeof(float));
	float *J = memory;
	float *A = J + MAX_JOINT_ROWS * 2 * SOLVER_ROW;
	float *c = A + MAX_JOINT_ROWS * SOLVER_ROW;
	float *cfm = c + SOLVER_ROW;
	float *lo = cfm + SOLVER_ROW;
	float *hi = lo + SOLVER_ROW;
	float *v = hi + SOLVER_ROW;
	float *rhs = v + 2 * SOLVER_ROW;
	int *findex = (int *)(rhs + SOLVER_ROW);
	float *buffer = (float *)(findex + SOLVER_ROW);

	JointSize size;
	joint->GetSize(&size);
	int m = size.m_numRows;
	int nub = size.m_unk4;
	int i;
	memset(J, 0, MAX_JOINT_ROWS * 2 * SOLVER_ROW * sizeof(float));
	for (i = 0; i < m; i++)
	{
		c[i] = 0.0f;
		cfm[i] = m_unk1E134;
		lo[i] = g_minusInfinity.m_value;
		hi[i] = g_infinity.m_value;
		findex[i] = -1;
	}

	JointRows rows;
	rows.m_fps = m_unk1E124;
	rows.m_erp = m_unk1E138;
	rows.m_J1l = J;
	rows.m_J1a = J + 4;
	rows.m_J2l = J + m * SOLVER_ROW;
	rows.m_J2a = rows.m_J2l + 4;
	rows.m_c = c;
	rows.m_cfm = cfm;
	rows.m_lo = lo;
	rows.m_hi = hi;
	rows.m_findex = findex;
	joint->GetRows(&rows);

	const Vector4 *in = (const Vector4 *)J;
	Vector4 *out = (Vector4 *)buffer;
	MultiplyInverseMass(out, in, m, bodies[0]->m_inverseMass, *inverseInertias[0]);
	memset(A, 0, MAX_JOINT_ROWS * SOLVER_ROW * sizeof(float));
	Multiply2Sym(A, buffer, rows.m_J1l, m);
	if (bodies[1])
	{
		MultiplyInverseMass(out, in, m, bodies[1]->m_inverseMass, *inverseInertias[1]);
		MultiplyAdd2Sym(A, buffer + m * SOLVER_ROW, rows.m_J2l, m);
	}

	float fps = m_unk1E124;
	for (i = 0; i < m; i++)
		A[i * (SOLVER_ROW + 1)] += fps * cfm[i];

	RigidBody *body = bodies[0];
	v[0] = fps * body->m_speed.x + body->m_inverseMass * body->m_force.x;
	v[1] = fps * body->m_speed.y + body->m_inverseMass * body->m_force.y;
	v[2] = fps * body->m_speed.z + body->m_inverseMass * body->m_force.z;
	v[3] = 0.0f;
	RotateInverse(*(Vector3 *)(v + 4), *inverseInertias[0], body->m_unk140);
	v[4] += fps * bodies[0]->m_unk120.x;
	v[5] += fps * bodies[0]->m_unk120.y;
	v[6] += fps * bodies[0]->m_unk120.z;
	v[7] = 0.0f;
	body = bodies[1];
	if (body)
	{
		v[8] = fps * body->m_speed.x + body->m_inverseMass * body->m_force.x;
		v[9] = fps * body->m_speed.y + body->m_inverseMass * body->m_force.y;
		v[10] = fps * body->m_speed.z + body->m_inverseMass * body->m_force.z;
		v[11] = 0.0f;
		RotateInverse(*(Vector3 *)(v + 12), *inverseInertias[1], body->m_unk140);
		v[12] += fps * bodies[1]->m_unk120.x;
		v[13] += fps * bodies[1]->m_unk120.y;
		v[14] += fps * bodies[1]->m_unk120.z;
		v[15] = 0.0f;
	}

	if (bodies[1])
		GetRightSide(rhs, rows.m_J1l, rows.m_J2l, v, rows.m_c, fps, m);
	else
		GetRightSide(rhs, rows.m_J1l, v, rows.m_c, fps, m);
	m_solver.Solve(m, nub, A, c, rhs, v, lo, hi, findex, buffer);

	RigidBody *first = bodies[0];
	RigidBody *second = bodies[1];
	Vector4 force[2][2];
	Multiply1(force[0], (const Vector4 *)rows.m_J1l, c, m);
	first->m_force.x += force[0][0].x;
	first->m_force.y += force[0][0].y;
	first->m_force.z += force[0][0].z;
	first->m_unk140.x += force[0][1].x;
	first->m_unk140.y += force[0][1].y;
	first->m_unk140.z += force[0][1].z;
	if (second)
	{
		Multiply1(force[1], (const Vector4 *)rows.m_J2l, c, m);
		bodies[1]->m_force.x += force[1][0].x;
		bodies[1]->m_force.y += force[1][0].y;
		bodies[1]->m_force.z += force[1][0].z;
		bodies[1]->m_unk140.x += force[1][1].x;
		bodies[1]->m_unk140.y += force[1][1].y;
		bodies[1]->m_unk140.z += force[1][1].z;
	}

	JointLimits *limits = joint->m_limits;
	if (limits)
	{
		bool isBroken = false;
		if (limits->m_flags & 4)
		{
			float limit = GetSquare(limits->m_unk4);
			if (GetLengthSquared(force[0][0]) > limit || (second && GetLengthSquared(force[1][0]) > limit))
				isBroken = true;
		}
		if (!isBroken && (limits->m_flags & 8))
		{
			float limit = GetSquare(limits->m_unk8);
			if (GetLengthSquared(force[0][1]) > limit || (second && GetLengthSquared(force[1][1]) > limit))
				isBroken = true;
		}
		if (isBroken)
		{
			joint->m_flags &= ~4;
			limits->m_flags |= 1;
			if (limits->m_flags & 2)
			{
				first->RemoveLink(&joint->m_links[1]);
				if (second)
					second->RemoveLink(&joint->m_links[0]);
			}
			if (limits->m_flags & 0x10)
			{
				first->m_flags |= 2;
				if (second)
					second->m_flags |= 2;
			}
		}
	}
}

#ifdef __PSP__
// port: a contact of loose things, with each other or with the track. The solver takes 20 microseconds for each and a pile has a hundred of them in a step. This is
// the same task, one push along the normal and two of friction that depend on it, each solved alone and all of them twice. What touches a car keeps the solver, and a driver in a stunt
struct ContactRow
{
	Vector3 m_direction, m_turnA, m_turnB;		// the last two: how a push of 1 in this direction turns the bodies
	Vector3 m_armA, m_armB;
	float m_inverse, m_target, m_push;
};
enum { PASSES = 2 };
bool HasSimpleDrivers();		// Contacts.cpp
static bool IsLooseContact(const Joint *joint, const RigidBody *a, const RigidBody *b, bool hasSimpleDrivers)
{
	static const bool isOld = getenv("FLATOUT_ALLCONTACTS") != NULL;
	const unsigned int others = hasSimpleDrivers ? 0 : 0x2000;
	return !isOld && !joint->m_limits && !(a->m_flags & others) && !(a->m_shape.m_category & 4) && (!b || (!(b->m_flags & others) && !(b->m_shape.m_category & 4)));
}
static void StepLooseContact(const ContactJoint &joint, RigidBody &a, RigidBody *b, const Matrix &inverseA, const Matrix *inverseB, float fps, float erp, float softness)
{
	const ContactPoint &contact = *joint.m_contact;
	const float massA = a.m_inverseMass, massB = b ? b->m_inverseMass : 0.0f;
	Vector3 armA, armB(0.0f, 0.0f, 0.0f);
	armA.SetDifference(contact.m_point, *(const Vector3 *)a.m_matrix.m[3]);
	if (b)
		armB.SetDifference(contact.m_point, *(const Vector3 *)b->m_matrix.m[3]);
	ContactRow rows[3];
	rows[0].m_direction = contact.m_normal;
	GetPlaneSpace(contact.m_normal, rows[1].m_direction, rows[2].m_direction);
	// the change of speed without this contact, as in StepJoint
	Vector3 moveA = a.m_speed * fps + a.m_force * massA, turnA, moveB(0.0f, 0.0f, 0.0f), turnB(0.0f, 0.0f, 0.0f);
	RotateInverse(turnA, inverseA, a.m_unk140);
	turnA += a.m_unk120 * fps;
	if (b)
	{
		moveB = b->m_speed * fps + b->m_force * massB;
		RotateInverse(turnB, *inverseB, b->m_unk140);
		turnB += b->m_unk120 * fps;
	}
	const int numRows = joint.m_flags & 1 ? 3 : 1;
	for (int i = 0; i < numRows; i++)
	{
		ContactRow &row = rows[i];
		SetCross(row.m_armA, armA, row.m_direction);
		RotateInverse(row.m_turnA, inverseA, row.m_armA);
		float sum = massA + massB + fps * softness + row.m_armA.Dot(row.m_turnA);
		if (b)
		{
			SetCross(row.m_armB, armB, row.m_direction);
			RotateInverse(row.m_turnB, *inverseB, row.m_armB);
			sum += row.m_armB.Dot(row.m_turnB);
		}
		row.m_inverse = 1.0f / sum;
		row.m_target = 0.0f;
		row.m_push = 0.0f;
	}
	const float depth = contact.m_depth < 0.0f ? 0.0f : contact.m_depth > 0.5f ? 0.5f : contact.m_depth;
	float target = fps * erp * depth;
	if (joint.m_flags & 2)
	{
		float outgoing = a.m_speed.Dot(rows[0].m_direction) + a.m_unk120.Dot(rows[0].m_armA);
		if (b)
			outgoing -= b->m_speed.Dot(rows[0].m_direction) + b->m_unk120.Dot(rows[0].m_armB);
		if (outgoing < -0.05f && -(joint.m_restitution * outgoing) > target)
			target = -(joint.m_restitution * outgoing);
	}
	rows[0].m_target = target * fps;
	float most = 0.0f;		// the friction, from the first push alone, as the solver does it
	for (int pass = 0; pass < PASSES; pass++)
	{
		for (int i = 0; i < numRows; i++)
		{
			ContactRow &row = rows[i];
			float speed = moveA.Dot(row.m_direction) + turnA.Dot(row.m_armA);
			if (b)
				speed -= moveB.Dot(row.m_direction) + turnB.Dot(row.m_armB);
			float push = row.m_push + (row.m_target - speed - fps * softness * row.m_push) * row.m_inverse;
			if (!i)
				push = push < 0.0f ? 0.0f : push;
			else
				push = push > most ? most : push < -most ? -most : push;
			if (!i && !pass)
				most = push * joint.m_friction;
			const float change = push - row.m_push;
			if (change == 0.0f)
				continue;
			row.m_push = push;
			moveA += row.m_direction * (change * massA);
			turnA += row.m_turnA * change;
			if (b)
			{
				moveB -= row.m_direction * (change * massB);
				turnB -= row.m_turnB * change;
			}
		}
	}
	Vector3 force = rows[0].m_direction * rows[0].m_push;
	for (int i = 1; i < numRows; i++)
		force += rows[i].m_direction * rows[i].m_push;
	Vector3 torque;
	SetCross(torque, armA, force);
	a.m_force += force;
	a.m_unk140 += torque;
	if (b)
	{
		SetCross(torque, armB, force);
		b->m_force -= force;
		b->m_unk140 -= torque;
	}
}
#endif

// FUNCTION: FLATOUT 0x004b60d0
// name: inferred - takes the torque away that a turning body needs to keep its axis
// origin: ODE 0.5 ode/src/stepfast.cpp dInternalStepIslandFast, changed: a function of its own, both products in assembly
void AddGyroTorque(Vector3 &torque, const Vector3 &angularSpeed, const Matrix &inertia)
{
	Vector3 momentum;
	RotateInverse(momentum, inertia, angularSpeed);
	SubtractCross(torque, angularSpeed, momentum);
}

// FUNCTION: FLATOUT 0x004b69c0
// name: sdk - ODE 0.5 "dInternalStepIslandFast"
// origin: ODE 0.5 ode/src/stepfast.cpp dInternalStepIslandFast, changed: one iteration, the rows of a joint are made in the step of the joint, 4x4 matrices
void PhysicsWorld::StepIsland(PointerList<RigidBody *> &bodies, PointerList<Joint *> &joints)
{
	m_stepSeconds = m_seconds;
	m_unk1E130 = m_unk1E124;
	RigidBody **bodyList = bodies.Begin();
	int numBodies = bodies.GetCount();
	Joint **jointList = joints.Begin();
	int numJoints = joints.GetCount();
	Matrix *inverseInertias = (Matrix *)_alloca(numBodies * sizeof(Matrix));
	int i;
	for (i = 0; i < numBodies; i++)
	{
		RigidBody *body = bodyList[i];
		Matrix inertia;
		body->m_unk12C = i;
		GetWorldInertia(body->m_inertia, body->m_inverseInertia, body->m_matrix, inertia, inverseInertias[i]);
		AddGyroTorque(body->m_unk140, body->m_unk120, inertia);
	}
#ifdef __PSP__
	const bool hasSimpleDrivers = HasSimpleDrivers();
#endif
	for (i = 0; i < numJoints; i++)
	{
		Joint *joint = jointList[i];
		if (!(joint->m_flags & 4))
			continue;
		RigidBody *pair[2];
		Matrix *pairInertias[2];
		pair[0] = joint->m_links[0].m_body;
		pair[1] = joint->m_links[1].m_body;
		pairInertias[0] = &inverseInertias[pair[0]->m_unk12C];
		if (pair[1])
			pairInertias[1] = &inverseInertias[pair[1]->m_unk12C];
#ifdef __PSP__
		if (joint >= m_contactJoints && joint < m_contactJoints + MAX_CONTACTS && IsLooseContact(joint, pair[0], pair[1], hasSimpleDrivers))
		{
			StepLooseContact(*(const ContactJoint *)joint, *pair[0], pair[1], *pairInertias[0], pair[1] ? pairInertias[1] : NULL, m_unk1E124, m_unk1E138, m_unk1E134);
			continue;
		}
#endif
		StepJoint(joint, pair, pairInertias);
	}
	for (i = 0; i < numBodies; i++)
	{
		RigidBody *body = bodyList[i];
		body->Unk4abfd0(m_stepSeconds, inverseInertias[i]);
		body->m_unk12C = 1;
	}
}
