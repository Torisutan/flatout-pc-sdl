#include "SpirvShader.h"
#include "materials.h"
#include <map>
#include <string.h>

// The shaders have no branches, so a register is just the number of the value that was last written to it
namespace
{
typedef unsigned int Id;
typedef std::vector<unsigned int> Words;

enum Op
{
	OpExtInstImport = 11, OpExtInst = 12, OpMemoryModel = 14, OpEntryPoint = 15, OpExecutionMode = 16, OpCapability = 17, OpTypeVoid = 19, OpTypeBool = 20, OpTypeInt = 21,
	OpTypeFloat = 22, OpTypeVector = 23, OpTypeImage = 25, OpTypeSampledImage = 27, OpTypeArray = 28, OpTypeStruct = 30, OpTypePointer = 32, OpTypeFunction = 33,
	OpConstant = 43, OpConstantComposite = 44, OpFunction = 54, OpFunctionEnd = 56, OpVariable = 59, OpLoad = 61, OpStore = 62, OpAccessChain = 65, OpDecorate = 71,
	OpMemberDecorate = 72, OpVectorShuffle = 79, OpCompositeConstruct = 80, OpCompositeExtract = 81, OpImageSampleImplicitLod = 87, OpImageSampleExplicitLod = 88, OpImageSampleDrefExplicitLod = 90, OpImage = 100, OpImageQuerySizeLod = 103, OpConvertFToS = 110, OpConvertSToF = 111, OpFNegate = 127,
	OpIAdd = 128, OpFAdd = 129, OpFSub = 131, OpFMul = 133, OpFDiv = 136, OpFMod = 141, OpVectorTimesScalar = 142, OpDot = 148, OpLogicalOr = 166, OpLogicalAnd = 167, OpSelect = 169, OpFOrdEqual = 180,
	OpDPdx = 207, OpDPdy = 208,
	OpFOrdNotEqual = 182, OpFOrdLessThan = 184, OpFOrdGreaterThan = 186, OpFOrdLessThanEqual = 188, OpFOrdGreaterThanEqual = 190, OpSelectionMerge = 247, OpLabel = 248,
	OpBranchConditional = 250, OpKill = 252, OpReturn = 253
};
enum Extended { FAbs = 4, Floor = 8, Fract = 10, Pow = 26, Log2 = 30, Sqrt = 31, InverseSqrt = 32, FMin = 37, FMax = 40, FClamp = 43, FMix = 46, Cross = 68, Normalize = 69, Reflect = 71 };		// of GLSL.std.450
enum Storage { UniformConstant = 0, Input = 1, Uniform = 2, Output = 3 };
enum Decoration { Block = 2, ArrayStride = 6, BuiltIn = 11, Location = 30, Binding = 33, DescriptorSet = 34, Offset = 35 };

struct Writer
{
	Writer(bool pixel, int numConstants, unsigned int cubes) : m_pixel(pixel), m_cubes(cubes)
	{
		m_result.m_numConstants = numConstants;
		m_extended = NewId();
		m_void = Type(OpTypeVoid);
		m_bool = Type(OpTypeBool);
		m_int = Type(OpTypeInt, { 32, 1 });
		m_float = Type(OpTypeFloat, { 32 });
		for (Id size = 2; size <= 4; size++)
			m_vector[size] = Type(OpTypeVector, { m_float, size });
		m_vectorBool = Type(OpTypeVector, { m_bool, 4 });
		m_main = NewId();
		m_zero = Splat(0);
		m_one = Splat(1);

		// The four numbers of the port and the constants of the game in one block
		Id length = Type(OpTypeInt, { 32, 0 }), count = NewId();
		Add(m_globals, OpConstant, { length, count, (Id)numConstants });
		Id array = Type(OpTypeArray, { m_vector[4], count }), block = Type(OpTypeStruct, { m_vector[4], array });
		Add(m_decorations, OpDecorate, { array, ArrayStride, 16 });
		Add(m_decorations, OpDecorate, { block, Block });
		Add(m_decorations, OpMemberDecorate, { block, 0, Offset, 0 });
		Add(m_decorations, OpMemberDecorate, { block, 1, Offset, 16 });
		m_block = Variable(block, Uniform);
		m_blockVector = Type(OpTypePointer, { Uniform, m_vector[4] });
		Add(m_decorations, OpDecorate, { m_block, DescriptorSet, pixel ? 3u : 1u });
		Add(m_decorations, OpDecorate, { m_block, Binding, 0 });
		m_port = pixel ? 0 : Load(m_vector[4], Value(OpAccessChain, m_blockVector, { m_block, Integer(0) }));
	}

	Id NewId() { return m_numIds++; }
	static void Add(Words &to, Op op, const Words &operands)
	{
		to.push_back((Id)(operands.size() + 1) << 16 | op);
		to.insert(to.end(), operands.begin(), operands.end());
	}
	Id Type(Op op, const Words &operands = Words())
	{
		Words key = operands, all = { 0 };
		key.push_back(op);
		Id &type = m_types[key];	// each may be there only once
		if (!type)
		{
			type = all[0] = NewId();
			all.insert(all.end(), operands.begin(), operands.end());
			Add(m_globals, op, all);
		}
		return type;
	}
	Id Variable(Id type, Storage storage)
	{
		Id pointer = Type(OpTypePointer, { storage, type }), variable = NewId();
		Add(m_globals, OpVariable, { pointer, variable, storage });
		return variable;
	}
	// One that goes from one stage to the next
	Id Interface(Id type, Storage storage, Decoration decoration, Id number)
	{
		Id variable = Variable(type, storage);
		Add(m_decorations, OpDecorate, { variable, decoration, number });
		m_interface.push_back(variable);
		return variable;
	}
	Id Constant(Id type, Id bits)
	{
		Id &constant = m_constants[std::make_pair(type, bits)];
		if (!constant)
		{
			constant = NewId();
			Add(m_globals, OpConstant, { type, constant, bits });
		}
		return constant;
	}
	Id Integer(int value) { return Constant(m_int, (Id)value); }
	Id Float(float value)
	{
		Id bits;
		memcpy(&bits, &value, sizeof(bits));
		return Constant(m_float, bits);
	}
	Id Splat(float value)
	{
		Id part = Float(value);
		Id &constant = m_constants[std::make_pair(m_vector[4], part)];
		if (!constant)
		{
			constant = NewId();
			Add(m_globals, OpConstantComposite, { m_vector[4], constant, part, part, part, part });
		}
		return constant;
	}

	Id Value(Op op, Id type, const Words &operands)
	{
		Words all = { type, NewId() };
		all.insert(all.end(), operands.begin(), operands.end());
		Add(m_body, op, all);
		return all[1];
	}
	Id Math(Op op, Id a, Id b) { return Value(op, m_vector[4], { a, b }); }
	Id Call(Extended function, Id type, const Words &operands)
	{
		Words all = { m_extended, (Id)function };
		all.insert(all.end(), operands.begin(), operands.end());
		return Value(OpExtInst, type, all);
	}
	Id Load(Id type, Id from) { return Value(OpLoad, type, { from }); }
	Id Part(Id vector, Id component) { return Value(OpCompositeExtract, m_float, { vector, component }); }
	Id Repeat(Id value) { return Value(OpCompositeConstruct, m_vector[4], { value, value, value, value }); }
	Id Cut(Id value) { return Call(FClamp, m_vector[4], { value, m_zero, m_one }); }
	Id Number(Op comparison, Id a, Id b) { return Value(OpSelect, m_vector[4], { Value(comparison, m_vectorBool, { a, b }), m_one, m_zero }); }

	Id &Register(ShaderFile file, int index)
	{
		Id &value = m_registers[std::make_pair(file, index)];
		if (!value)
			value = file == FILE_COLOR && index == 0 ? m_one : m_zero;
		return value;
	}
	Id Source(const ShaderSource &source)
	{
		Id value;
		if (source.m_file == FILE_CONSTANT)
		{
			Id index = Integer(source.m_index);
			if (source.m_relative)
				index = Value(OpIAdd, m_int, { m_address ? m_address : Integer(0), index });
			value = m_sun && source.m_index == 2 && !source.m_relative ? m_sun : Load(m_vector[4], Value(OpAccessChain, m_blockVector, { m_block, Integer(1), index }));
		}
		else
			value = Register(source.m_file, source.m_index);
		const unsigned char *s = source.m_swizzle;
		if (s[0] != 0 || s[1] != 1 || s[2] != 2 || s[3] != 3)
			value = Value(OpVectorShuffle, m_vector[4], { value, value, s[0], s[1], s[2], s[3] });
		if (source.m_modifier == MODIFIER_BIAS)
			value = Math(OpFSub, value, Splat(0.5f));
		else if (source.m_modifier == MODIFIER_BX2)
			value = Math(OpFSub, Math(OpFMul, value, Splat(2)), m_one);
		else if (source.m_modifier == MODIFIER_INVERT)
			value = Math(OpFSub, m_one, value);
		return source.m_negative ? Value(OpFNegate, m_vector[4], { value }) : value;
	}
	Id Sample(int index, Id blur = 0)
	{
		Id &sampler = m_samplers[index];
		bool cube = (m_cubes & 1 << index) != 0;
		if (!sampler)
		{
			Id image = Type(OpTypeImage, { m_float, cube ? 3u : 1u, 0, 0, 0, 1, 0 });
			m_samplerTypes[index] = Type(OpTypeSampledImage, { image });
			sampler = Variable(m_samplerTypes[index], UniformConstant);
			Add(m_decorations, OpDecorate, { sampler, DescriptorSet, 2 });
			Add(m_decorations, OpDecorate, { sampler, Binding, (Id)index });
			if (m_result.m_numSamplers <= index)
				m_result.m_numSamplers = index + 1;
		}
		Id place = Register(FILE_TEXTURE, index);
		Words shuffle = { place, place, 0, 1 };
		if (cube)
			shuffle.push_back(2);
		place = Value(OpVectorShuffle, m_vector[cube ? 3 : 2], shuffle);
		Id picture = Load(m_samplerTypes[index], sampler);
		if (cube)
			place = StayOnSide(picture, place);
		if (blur)
			return Value(OpImageSampleImplicitLod, m_vector[4], { picture, place, 1, blur });
		return Value(OpImageSampleImplicitLod, m_vector[4], { picture, place });
	}
	// Vulkan always mixes the pixels at the edges of a cube with those of the next side, Direct3D 9 never. So nothing is read closer to an edge than half a pixel
	Id StayOnSide(Id picture, Id place)
	{
		m_asksSize = true;
		Id image = Type(OpTypeImage, { m_float, 3, 0, 0, 0, 1, 0 }), whole2 = Type(OpTypeVector, { m_int, 2 });
		Id size = Value(OpImageQuerySizeLod, whole2, { Value(OpImage, image, { picture }), Integer(0) });
		size = Value(OpConvertSToF, m_float, { Value(OpCompositeExtract, m_int, { size, 0 }) });
		Id parts[3], sizes[3];
		for (int i = 0; i < 3; i++)
		{
			parts[i] = Part(place, i);
			sizes[i] = Call(FAbs, m_float, { parts[i] });
		}
		Id largest = Call(FMax, m_float, { Call(FMax, m_float, { sizes[0], sizes[1] }), sizes[2] });
		Id limit = Value(OpFMul, m_float, { largest, Value(OpFSub, m_float, { Float(1), Value(OpFDiv, m_float, { Float(1), size }) }) }), least = Value(OpFNegate, m_float, { limit });
		for (int i = 0; i < 3; i++)
		{
			Id isSide = Value(OpFOrdGreaterThanEqual, m_bool, { sizes[i], largest });
			parts[i] = Value(OpSelect, m_float, { isSide, parts[i], Call(FClamp, m_float, { parts[i], least, limit }) });
		}
		return Value(OpCompositeConstruct, m_vector[3], { parts[0], parts[1], parts[2] });
	}
	Id Result(const ShaderInstruction &instruction)
	{
		Id s[3] = { 0, 0, 0 }, value = 0;
		for (int i = 0; i < instruction.m_numSources; i++)
			s[i] = Source(instruction.m_sources[i]);
		switch (instruction.m_op)
		{
		case OP_MOV: value = s[0]; break;
		case OP_ADD: value = Math(OpFAdd, s[0], s[1]); break;
		case OP_SUB: value = Math(OpFSub, s[0], s[1]); break;
		case OP_MUL: value = Math(OpFMul, s[0], s[1]); break;
		case OP_MAD: value = Math(OpFAdd, Math(OpFMul, s[0], s[1]), s[2]); break;
		case OP_DP3:
			for (int i = 0; i < 2; i++)
				s[i] = Value(OpVectorShuffle, m_vector[3], { s[i], s[i], 0, 1, 2 });
			value = Repeat(Value(OpDot, m_float, { s[0], s[1] }));
			break;
		case OP_DP4: value = Repeat(Value(OpDot, m_float, { s[0], s[1] })); break;
		case OP_MIN: value = Call(FMin, m_vector[4], { s[0], s[1] }); break;
		case OP_MAX: value = Call(FMax, m_vector[4], { s[0], s[1] }); break;
		case OP_SLT: value = Number(OpFOrdLessThan, s[0], s[1]); break;
		case OP_SGE: value = Number(OpFOrdGreaterThanEqual, s[0], s[1]); break;
		case OP_RCP: value = Repeat(Value(OpFDiv, m_float, { Float(1), Part(s[0], 0) })); break;
		case OP_RSQ:
			value = Call(FMax, m_float, { Call(FAbs, m_float, { Part(s[0], 0) }), Float(1e-30f) });
			value = Repeat(Call(InverseSqrt, m_float, { value }));
			break;
		case OP_LRP: value = Math(OpFAdd, Math(OpFMul, s[0], Math(OpFSub, s[1], s[2])), s[2]); break;
		case OP_TEX: value = m_isPaint && instruction.m_index == 1 ? SamplePaint() : Sample(instruction.m_index); break;
		}
		if (instruction.m_shift)
			value = Math(OpFMul, value, Splat(instruction.m_shift == 1 ? 2.0f : instruction.m_shift == 2 ? 4.0f : 0.5f));
		return instruction.m_saturate ? Cut(value) : value;
	}
	void Assign(const ShaderInstruction &instruction, Id value)
	{
		Id &old = Register(instruction.m_file, instruction.m_index);
		int mask = instruction.m_mask;
		old = (mask & 15) == 15 ? value
			: Value(OpVectorShuffle, m_vector[4], { old, value, mask & 1 ? 4u : 0u, mask & 2 ? 5u : 1u, mask & 4 ? 6u : 2u, mask & 8 ? 7u : 3u });
	}
	void WriteBody(const ShaderCode &code)
	{
		Id first = 0;
		for (size_t i = 0; i < code.m_instructions.size(); i++)
		{
			const ShaderInstruction &instruction = code.m_instructions[i];
			Id value = Result(instruction);
			if (instruction.m_file == FILE_ADDRESS)
			{
				m_address = Value(OpConvertFToS, m_int, { Call(Floor, m_float, { Part(value, 0) }) });
				continue;
			}
			// Of a pair, both values are there before the first is written
			if (i + 1 < code.m_instructions.size() && code.m_instructions[i + 1].m_paired)
			{
				first = value;
				continue;
			}
			if (instruction.m_paired && i)
				Assign(code.m_instructions[i - 1], first);
			Assign(instruction, value);
		}
	}

	void ReadVertex(const ShaderCode *code)
	{
		for (int i = 0; i < NUM_INPUTS; i++)
		{
			bool used = !code && (i == INPUT_POSITION || i == INPUT_COLOR || i == INPUT_TEXCOORD0 || i == INPUT_TEXCOORD1);
			for (size_t j = 0; code && j < code->m_instructions.size(); j++)
			{
				const ShaderInstruction &instruction = code->m_instructions[j];
				for (int k = 0; k < instruction.m_numSources; k++)
					used |= instruction.m_sources[k].m_file == FILE_INPUT && instruction.m_sources[k].m_index == i;
			}
			if (!used)
				continue;
			m_result.m_inputs |= 1u << i;
			Id value = Load(m_vector[4], Interface(m_vector[4], Input, Location, i));
			if (i == INPUT_COLOR)	// its bytes are blue, green, red, alpha
				value = Value(OpVectorShuffle, m_vector[4], { value, value, 2, 1, 0, 3 });
			Register(FILE_INPUT, i) = value;
		}
	}
	// In Direct3D 9 the middle of a pixel is at a whole number instead of a half
	void WriteVertex()
	{
		Id position = Register(FILE_POSITION, 0), w = Part(position, 3);
		Id x = Value(OpFAdd, m_float, { Part(position, 0), Value(OpFMul, m_float, { Part(m_port, 0), w }) });
		Id y = Value(OpFSub, m_float, { Part(position, 1), Value(OpFMul, m_float, { Part(m_port, 1), w }) });
		position = Value(OpCompositeConstruct, m_vector[4], { x, y, Part(position, 2), w });
		Add(m_body, OpStore, { Interface(m_vector[4], Output, BuiltIn, 0), position });
		for (int i = 0; i < 6; i++)
		{
			Id value = i < 2 ? Cut(Register(FILE_COLOR, i)) : Register(FILE_COORDINATE, i - 2);
			Add(m_body, OpStore, { Interface(m_vector[4], Output, Location, i), value });
		}
		Add(m_body, OpReturn, {});
	}
	// The alpha test compares the 8 bits that the picture gets
	void WritePixel(int function, int reference)
	{
		static const Op tests[] = { OpFOrdLessThan, OpFOrdEqual, OpFOrdLessThanEqual, OpFOrdGreaterThan, OpFOrdNotEqual, OpFOrdGreaterThanEqual };	// D3DCMP_LESS and so on
		Id color = Register(FILE_TEMP, 0);
		if (function == 1)
		{
			Add(m_body, OpKill, {});
			return;
		}
		if (function >= 2 && function <= 7)
		{
			Id alpha = Call(FClamp, m_float, { Part(color, 3), Float(0), Float(1) });
			alpha = Call(Floor, m_float, { Value(OpFAdd, m_float, { Value(OpFMul, m_float, { alpha, Float(255) }), Float(0.5f) }) });
			Id passes = Value(tests[function - 2], m_bool, { alpha, Float((float)reference) });
			KillUnless(passes);
		}
		Id zero = Repeat(Float(0));		// as in GlShader.cpp
		color = KeepAlpha(Call(FClamp, m_vector[4], { color, zero, Repeat(Float(16)) }), Call(FClamp, m_vector[4], { color, zero, m_one }));
		Add(m_body, OpStore, { Interface(m_vector[4], Output, Location, 0), color });
		Add(m_body, OpReturn, {});
	}

	// ---- Shadows, see s_shadowFunctions in GlShader.cpp. Without branches: first the map is chosen, then it is read ----
	Id Single(Op op, Id a, Id b) { return Value(op, m_float, { a, b }); }
	Id Shadow(int row) { return Load(m_vector[4], Value(OpAccessChain, m_blockVector, { m_shadowBlock, Integer(0), Integer(row) })); }
	enum { CAMERA = 0, TO_LIGHT = 4, VOLUME = TO_LIGHT + 4 * NUM_SHADOW_MAPS, VIEWPORT, SUN, LIGHT, UNDER, TILES, POINT = TILES + NUM_SHADOW_MAPS, NUM_ROWS };
	Id Transform(int row, Id x, Id y, Id z)
	{
		Id sum = Math(OpFAdd, Math(OpFMul, Shadow(row), Repeat(x)), Math(OpFMul, Shadow(row + 1), Repeat(y)));
		return Math(OpFAdd, Math(OpFAdd, sum, Math(OpFMul, Shadow(row + 2), Repeat(z))), Shadow(row + 3));
	}
	Id Choose(Id condition, Id a, Id b) { return Value(OpSelect, m_vector[4], { Value(OpCompositeConstruct, m_vectorBool, { condition, condition, condition, condition }), a, b }); }
	// As in GlShader.cpp
	Id GetOrder()
	{
		Id place = GetScreenPlace(), p[2], q[2];
		for (int i = 0; i < 2; i++)
		{
			Id in4 = Single(OpFMod, Call(Floor, m_float, { Part(place, i) }), Float(4));
			q[i] = Call(Floor, m_float, { Single(OpFMul, in4, Float(0.5f)) });
			p[i] = Single(OpFMod, in4, Float(2));
		}
		Id coarse = Single(OpFAdd, Single(OpFMul, Float(2), Call(FAbs, m_float, { Single(OpFSub, p[0], p[1]) })), p[1]);
		Id fine = Single(OpFAdd, Single(OpFMul, Float(2), Call(FAbs, m_float, { Single(OpFSub, q[0], q[1]) })), q[1]);
		Id order = Single(OpFAdd, Single(OpFMul, Float(4), coarse), fine);
		return Single(OpFMul, Single(OpFAdd, order, Float(0.5f)), Float(1 / 16.0f));
	}
	// maps: the best one last
	Id ReadMaps(const std::vector<int> &maps, Id outside)
	{
		Id place = 0, tile = 0, found = 0, border = Single(OpFSub, Float(0.99f), Single(OpFMul, Float(0.2f), GetOrder()));
		for (int map : maps)
		{
			Id p = Transform(TO_LIGHT + map * 4, m_place[0], m_place[1], m_place[2]);
			Id side = Call(FMax, m_float, { Call(FAbs, m_float, { Part(p, 0) }), Call(FAbs, m_float, { Part(p, 1) }) });
			Id inside = Value(OpLogicalAnd, m_bool, { Value(OpFOrdLessThanEqual, m_bool, { side, border }), Value(OpFOrdLessThan, m_bool, { Part(p, 2), Float(1) }) });
			place = place ? Choose(inside, p, place) : p;
			tile = tile ? Choose(inside, Shadow(TILES + map), tile) : Shadow(TILES + map);
			found = found ? Value(OpLogicalOr, m_bool, { inside, found }) : inside;
		}
		Id point = Shadow(POINT), half = Float(0.5f), sum = 0;
		Id x = Single(OpFAdd, half, Single(OpFMul, half, Part(place, 0))), y = Single(OpFSub, half, Single(OpFMul, half, Part(place, 1)));
		x = Single(OpFAdd, Part(tile, 0), Single(OpFMul, x, Part(tile, 2)));
		y = Single(OpFAdd, Part(tile, 1), Single(OpFMul, y, Part(tile, 3)));
		Id columns[4], maps2d = Load(m_mapsType, m_maps);
		for (int i = 0; i < 4; i++)
			columns[i] = Single(OpFAdd, x, Single(OpFMul, Part(point, 0), Float(i - 1.0f)));
		for (int j = 0; j < 4; j++)
		{
			Id row = Single(OpFAdd, y, Single(OpFMul, Part(point, 1), Float(j - 1.0f)));
			for (int i = 0; i < 4; i++)
			{
				Id at = Value(OpCompositeConstruct, m_vector[2], { columns[i], row });
				Id lit = Value(OpImageSampleDrefExplicitLod, m_float, { maps2d, at, Part(place, 2), 2, Float(0) });
				sum = sum ? Single(OpFAdd, sum, lit) : lit;
			}
		}
		return Value(OpSelect, m_float, { found, Single(OpFMul, sum, Float(1 / 16.0f)), outside });
	}
	Id ReadSky()
	{
		Id p = Transform(TO_LIGHT + UNDER_MAP * 4, m_place[0], m_place[1], m_place[2]), tile = Shadow(TILES + UNDER_MAP), under = Shadow(UNDER), half = Float(0.5f), sum = 0;
		Id edge = Call(FMax, m_float, { Call(FAbs, m_float, { Part(p, 0) }), Call(FAbs, m_float, { Part(p, 1) }) });
		Id x = Single(OpFAdd, half, Single(OpFMul, half, Part(p, 0))), y = Single(OpFSub, half, Single(OpFMul, half, Part(p, 1))), maps2d = Load(m_mapsType, m_maps);
		for (int i = 0; i < 16; i++)
		{
			Id u = Single(OpFAdd, x, Single(OpFMul, Part(under, 0), Float(i % 4 - 1.5f))), v = Single(OpFAdd, y, Single(OpFMul, Part(under, 0), Float(i / 4 - 1.5f)));
			u = Single(OpFAdd, Part(tile, 0), Single(OpFMul, u, Part(tile, 2)));
			v = Single(OpFAdd, Part(tile, 1), Single(OpFMul, v, Part(tile, 3)));
			Id depth = Single(OpFAdd, Part(p, 2), Single(OpFMul, Part(under, 1), Float((i * 7 % 16 + 0.5f) / 16)));
			Id lit = Value(OpImageSampleDrefExplicitLod, m_float, { maps2d, Value(OpCompositeConstruct, m_vector[2], { u, v }), depth, 2, Float(0) });
			sum = sum ? Single(OpFAdd, sum, lit) : lit;
		}
		Id fade = Call(FClamp, m_float, { Single(OpFMul, Single(OpFSub, Float(0.99f), edge), Float(10)), Float(0), Float(1) });		// 0 outside of the map
		Id taken = Single(OpFMul, Part(under, 2), Single(OpFSub, Float(1), Single(OpFMul, sum, Float(1 / 16.0f))));
		return Single(OpFSub, Float(1), Single(OpFMul, taken, fade));
	}
	Id Sampler(int index, Id depth, Id &type)
	{
		type = Type(OpTypeSampledImage, { Type(OpTypeImage, { m_float, 1, depth, 0, 0, 1, 0 }) });
		Id sampler = Variable(type, UniformConstant);
		Add(m_decorations, OpDecorate, { sampler, DescriptorSet, 2 });
		Add(m_decorations, OpDecorate, { sampler, Binding, (Id)index });
		return sampler;
	}
	void AddRows(Id number)
	{
		Id count = NewId();
		Add(m_globals, OpConstant, { Type(OpTypeInt, { 32, 0 }), count, number });
		Id array = Type(OpTypeArray, { m_vector[4], count }), block = Type(OpTypeStruct, { array });
		Add(m_decorations, OpDecorate, { array, ArrayStride, 16 });
		Add(m_decorations, OpDecorate, { block, Block });
		Add(m_decorations, OpMemberDecorate, { block, 0, Offset, 0 });
		m_shadowBlock = Variable(block, Uniform);
		Add(m_decorations, OpDecorate, { m_shadowBlock, DescriptorSet, 3 });
		Add(m_decorations, OpDecorate, { m_shadowBlock, Binding, 1 });
		m_result.m_numBlocks = 2;
	}
	void StartShadows()
	{
		AddRows(NUM_ROWS);
		m_maps = Sampler(SHADOW_SAMPLER, 1, m_mapsType);
		m_strengths = Sampler(SHADOW_SAMPLER + 1, 0, m_strengthsType);
		m_result.m_numSamplers = NUM_RECEIVER_SAMPLERS;
	}
	Id GetScreenPlace()
	{
		if (!m_screenPlace)
			m_screenPlace = Load(m_vector[4], Interface(m_vector[4], Input, BuiltIn, 15));		// FragCoord
		return m_screenPlace;
	}
	// How much of the sun gets there: past the track in still, past what moves in moving, and how far it goes over into painted
	void ReadShadows(int receiver, Id painted, Id &still, Id &moving, Id &far)
	{
		Id place = GetScreenPlace(), volume = Shadow(VOLUME), viewport = Shadow(VIEWPORT), depth = Single(OpFDiv, Float(1), Part(place, 3)), sides[2];
		for (int i = 0; i < 2; i++)
		{
			Id side = Single(OpFMul, Single(OpFSub, Part(place, i), Part(viewport, i)), Part(volume, i + 2));
			side = Single(OpFSub, Single(OpFMul, side, Float(2)), Float(1));
			sides[i] = Single(OpFMul, Single(OpFMul, side, Part(volume, i)), depth);
		}
		Id world = Transform(CAMERA, sides[0], Value(OpFNegate, m_float, { sides[1] }), depth);
		for (int i = 0; i < 3; i++)
			m_place[i] = Part(world, i);
		still = ReadMaps({ 2, 1, 0 }, painted);
		moving = ReadMaps(receiver == SHADOWS_PAINTED ? std::vector<int>{ 4, 3 } : std::vector<int>{ 2, 4, 3 }, Float(1));
		far = Call(FClamp, m_float, { Single(OpFMul, Single(OpFSub, depth, Part(viewport, 2)), Part(viewport, 3)), Float(0), Float(1) });
	}
	Id Mix(Id a, Id b, Id share) { return Single(OpFAdd, a, Single(OpFMul, Single(OpFSub, b, a), share)); }
	Id Smaller(Id a, Id b) { return Call(FMin, m_float, { a, b }); }
	Id KeepAlpha(Id color, Id alpha) { return Value(OpVectorShuffle, m_vector[4], { color, alpha, 0, 1, 2, 7 }); }
	void LightSun()
	{
		Id light = Shadow(LIGHT), constant = Load(m_vector[4], Value(OpAccessChain, m_blockVector, { m_block, Integer(1), Integer(2) })), still, moving, far;
		Id painted = Single(OpFDiv, Part(constant, 1), Call(FMax, m_float, { Part(light, 1), Float(0.001f) }));
		painted = Call(FClamp, m_float, { Single(OpFDiv, Single(OpFSub, painted, Float(0.2f)), Float(0.8f)), Float(0), Float(1) });
		ReadShadows(SHADOWS_LIT, painted, still, moving, far);
		m_sunlit = Mix(Smaller(still, moving), painted, far);
		Id share = Single(OpFAdd, Float(0.2f), Single(OpFMul, Float(0.8f), m_sunlit));
		m_sun = KeepAlpha(Math(OpFMul, light, Repeat(share)), constant);
	}
	Id Vector(Op op, Id a, Id b) { return Value(op, m_vector[3], { a, b }); }
	Id Scale(Id vector, Id by) { return Value(OpVectorTimesScalar, m_vector[3], { vector, by }); }
	Id Dot3(Id a, Id b) { return Value(OpDot, m_float, { a, b }); }
	Id First3(Id vector) { return Value(OpVectorShuffle, m_vector[3], { vector, vector, 0, 1, 2 }); }
	Id GetHeight(int texture, Id u, Id v, Id level)
	{
		Id at = Value(OpCompositeConstruct, m_vector[2], { u, v }), color = Value(OpImageSampleExplicitLod, m_vector[4], { Load(m_samplerTypes[texture], m_samplers[texture]), at, 2, level });
		return Dot3(First3(color), Value(OpCompositeConstruct, m_vector[3], { Float(0.299f), Float(0.587f), Float(0.114f) }));
	}
	// 1 / size without a division by 0
	Id Invert(Id size) { return Value(OpFDiv, m_float, { GetSign(size), Call(FMax, m_float, { Call(FAbs, m_float, { size }), Float(1e-12f) }) }); }
	Id GetSign(Id value) { return Value(OpSelect, m_float, { Value(OpFOrdLessThan, m_bool, { value, Float(0) }), Float(-1), Float(1) }); }
	Id GetSunDirection()
	{
		Id rays = Value(OpCompositeConstruct, m_vector[3], { Part(Shadow(TO_LIGHT), 2), Part(Shadow(TO_LIGHT + 1), 2), Part(Shadow(TO_LIGHT + 2), 2) });
		return Value(OpFNegate, m_vector[3], { Call(Normalize, m_vector[3], { rays }) });
	}
	Id Between(Id value) { return Call(FClamp, m_float, { value, Float(0), Float(1) }); }
	// GetPaint in GlShader.cpp
	Id SamplePaint()
	{
		Id polished = Between(Part(Register(FILE_TEXTURE, 0), 3)), at = First3(Register(FILE_TEXTURE, 1));
		Id seen = Sample(1, Single(OpFMul, Single(OpFSub, Float(1), polished), Float(PAINT_BLUR)));
		Id rough = Call(FMix, m_float, { Float(0.5f), Float(0.15f), polished }), a2 = Single(OpFMul, rough, rough);
		a2 = Single(OpFMul, a2, a2);
		Id straight = Single(OpFAdd, Float(0.5f), Single(OpFMul, Float(0.5f), Dot3(Call(Normalize, m_vector[3], { at }), GetSunDirection())));
		Id spread = Single(OpFAdd, Single(OpFMul, straight, Single(OpFSub, a2, Float(1))), Float(1));
		Id down = Single(OpFMul, Single(OpFMul, spread, spread), Single(OpFAdd, Single(OpFMul, rough, Float(2)), Float(1)));
		Id coat = Smaller(Single(OpFDiv, Single(OpFMul, Float(PAINT_COAT), a2), down), Float(MAX_SHINE));
		return KeepAlpha(seen, Repeat(Single(OpFAdd, Single(OpFMul, Part(seen, 3), Float(0.7f)), coat)));
	}
	// GetMaterialShine in GlShader.cpp
	void Shine(const MaterialValues &values, bool mirror, Id coordinate)
	{
		if (!m_rough)		// SHINE_ROUND
		{
			m_rough = Call(Normalize, m_vector[3], { First3(coordinate) });
			Id place = Value(OpCompositeConstruct, m_vector[3], { m_place[0], m_place[1], m_place[2] });
			m_view = Call(Normalize, m_vector[3], { Vector(OpFSub, First3(Shadow(CAMERA + 3)), place) });
		}
		const float a2 = values.m_roughness * values.m_roughness * values.m_roughness * values.m_roughness, base = values.m_reflectance;
		Id toSun = GetSunDirection(), between = Call(Normalize, m_vector[3], { Vector(OpFAdd, toSun, m_view) });
		Id straight = Call(FMax, m_float, { Dot3(m_rough, between), Float(0) }), low = Call(FMax, m_float, { Dot3(m_view, between), Float(0) });
		Id spread = Single(OpFAdd, Single(OpFMul, Single(OpFMul, straight, straight), Float(a2 - 1)), Float(1));
		Id down = Single(OpFMul, Single(OpFMul, spread, spread), Single(OpFMul, Call(FMax, m_float, { Single(OpFMul, low, low), Float(0.1f) }), Float(values.m_roughness * 4 + 2)));
		Id fresnel = Single(OpFAdd, Float(base), Single(OpFMul, Float(GetEdgeReflectance(values)), Call(Pow, m_float, { Between(Single(OpFSub, Float(1), low)), Float(5) })));
		Id shine = Smaller(Single(OpFMul, Single(OpFDiv, Float(a2), down), fresnel), Float(MAX_SHINE));
		shine = Single(OpFMul, Single(OpFMul, shine, Call(FMax, m_float, { Dot3(m_rough, toSun), Float(0) })), m_sunlit);
		Id &color = Register(FILE_TEMP, 0), old = color, lit = Math(OpFAdd, old, Math(OpFMul, Shadow(LIGHT), Repeat(shine)));
		if (mirror && values.m_mirror > 0)
		{
			Id type = Type(OpTypeSampledImage, { Type(OpTypeImage, { m_float, 3, 0, 0, 0, 1, 0 }) }), surroundings = Variable(type, UniformConstant);
			Add(m_decorations, OpDecorate, { surroundings, DescriptorSet, 2 });
			Add(m_decorations, OpDecorate, { surroundings, Binding, (Id)SURROUNDINGS_SAMPLER });
			m_result.m_numSamplers = SURROUNDINGS_SAMPLER + 1;
			Id edge = Call(Pow, m_float, { Single(OpFSub, Float(1), Between(Dot3(m_rough, m_view))), Float(5) });
			Id at = Call(Reflect, m_vector[3], { Value(OpFNegate, m_vector[3], { m_view }), m_rough });
			Id seen = Value(OpImageSampleExplicitLod, m_vector[4], { Load(type, surroundings), at, 2, Float(values.m_roughness * MIRROR_BLUR) });
			Id share = Single(OpFMul, Single(OpFAdd, Float(base), Single(OpFMul, Float(GetEdgeReflectance(values)), edge)), Float(values.m_mirror));
			lit = Math(OpFAdd, lit, Math(OpFMul, Math(OpFSub, seen, lit), Repeat(share)));
		}
		color = KeepAlpha(lit, old);
	}
	// GetRelief in GlShader.cpp
	void AddRelief(int texture, bool relief)
	{
		Id place = GetScreenPlace(), volume = Shadow(VOLUME), viewport = Shadow(VIEWPORT), away = Single(OpFDiv, Float(1), Part(place, 3)), sides[2];
		for (int i = 0; i < 2; i++)
		{
			Id side = Single(OpFMul, Single(OpFSub, Part(place, i), Part(viewport, i)), Part(volume, i + 2));
			side = Single(OpFSub, Single(OpFMul, side, Float(2)), Float(1));
			sides[i] = Single(OpFMul, Single(OpFMul, side, Part(volume, i)), away);
		}
		Id ray = Vector(OpFSub, Scale(First3(Shadow(CAMERA)), sides[0]), Scale(First3(Shadow(CAMERA + 1)), sides[1]));
		ray = Vector(OpFAdd, ray, Scale(First3(Shadow(CAMERA + 2)), away));
		Id right = Value(OpDPdx, m_vector[3], { ray }), down = Value(OpDPdy, m_vector[3], { ray }), flat = Call(Cross, m_vector[3], { right, down });
		Id length = Call(FMax, m_float, { Call(Sqrt, m_float, { Dot3(flat, flat) }), Float(1e-12f) });
		flat = Scale(flat, Single(OpFDiv, GetSign(Value(OpFNegate, m_float, { Dot3(flat, ray) })), length));
		Id a = Call(Cross, m_vector[3], { down, flat }), b = Call(Cross, m_vector[3], { flat, right }), size = Invert(Dot3(right, a));
		a = Scale(a, size);
		b = Scale(b, size);

		Id &coordinate = Register(FILE_TEXTURE, texture), start = coordinate, dx = Value(OpDPdx, m_vector[4], { start }), dy = Value(OpDPdy, m_vector[4], { start }), grows[2], at[2];
		for (int i = 0; i < 2; i++)
			grows[i] = Vector(OpFAdd, Scale(a, Part(dx, i)), Scale(b, Part(dy, i)));
		Id view = Value(OpFNegate, m_vector[3], { Call(Normalize, m_vector[3], { ray }) }), slant = Dot3(view, flat);
		Id share = Call(FClamp, m_float, { Single(OpFSub, Float(2), Single(OpFMul, away, Float(2 / RELIEF_END))), Float(0), Float(1) });
		Sample(texture);		// for its variables
		m_asksSize = true;
		Id image = Type(OpTypeImage, { m_float, 1, 0, 0, 0, 1, 0 }), whole2 = Type(OpTypeVector, { m_int, 2 });
		Id points = Value(OpImageQuerySizeLod, whole2, { Value(OpImage, image, { Load(m_samplerTypes[texture], m_samplers[texture]) }), Integer(0) }), next[2], steps[2];
		for (int i = 0; i < 2; i++)
		{
			Id size = Value(OpConvertSToF, m_float, { Value(OpCompositeExtract, m_int, { points, (Id)i }) });
			Id wide = Single(OpFMul, Float(0.5f), Single(OpFAdd, Call(FAbs, m_float, { Part(dx, i) }), Call(FAbs, m_float, { Part(dy, i) })));
			next[i] = Call(FMax, m_float, { Single(OpFDiv, Float(1), size), wide });
			steps[i] = Single(OpFMul, next[i], size);
		}
		Id level = Call(Log2, m_float, { Call(FMax, m_float, { steps[0], steps[1] }) });
		Id shift = Single(OpFDiv, Single(OpFMul, share, Float(relief ? RELIEF_SHIFT : 0.0f)), Single(OpFAdd, slant, Float(0.4f)));
		shift = Single(OpFMul, shift, Single(OpFSub, GetHeight(texture, Part(start, 0), Part(start, 1), level), Float(0.5f)));
		Id along = Scale(Vector(OpFSub, view, Scale(flat, slant)), shift);
		for (int i = 0; i < 2; i++)
			at[i] = Single(OpFAdd, Part(start, i), Dot3(grows[i], along));
		coordinate = Value(OpCompositeConstruct, m_vector[4], { at[0], at[1], Part(start, 2), Part(start, 3) });

		Id slope = 0;
		for (int i = 0; i < 2; i++)
		{
			Id up = GetHeight(texture, i ? at[0] : Single(OpFAdd, at[0], next[0]), i ? Single(OpFAdd, at[1], next[1]) : at[1], level);
			Id low = GetHeight(texture, i ? at[0] : Single(OpFSub, at[0], next[0]), i ? Single(OpFSub, at[1], next[1]) : at[1], level);
			Id part = Scale(grows[i], Single(OpFDiv, Single(OpFSub, up, low), next[i]));
			slope = slope ? Vector(OpFAdd, slope, part) : part;
		}
		Id rough = Call(Normalize, m_vector[3], { Vector(OpFSub, flat, Scale(slope, Single(OpFMul, share, Float(relief ? RELIEF_BUMPS * 0.5f : 0.0f)))) });
		Id toSun = GetSunDirection();
		m_rough = rough;
		m_view = view;
		Id facing = Dot3(flat, toSun), more = Single(OpFDiv, Single(OpFSub, Dot3(rough, toSun), facing), Call(FMax, m_float, { facing, Float(0.3f) }));
		m_bump = Call(FClamp, m_float, { Single(OpFAdd, Float(1), more), Float(0), Float(2) });
		m_dent = Single(OpFAdd, Float(0.5f), Single(OpFMul, Float(0.5f), Dot3(rough, flat)));
	}
	// color * (sky + strength * now) / (1 + strength * before)
	void Relight(Id strength, Id now, Id before)
	{
		Id &color = Register(FILE_TEMP, 0), old = color;
		Id sky = ReadSky();
		if (m_bump)
		{
			sky = Single(OpFMul, sky, m_dent);
			now = Single(OpFMul, now, m_bump);
		}
		Id up = Math(OpFAdd, Repeat(sky), Math(OpFMul, strength, Repeat(now))), down = Math(OpFAdd, m_one, Math(OpFMul, strength, Repeat(before)));
		color = KeepAlpha(Math(OpFDiv, Math(OpFMul, old, up), down), old);
	}
	void ShadeGround(Id coordinate)
	{
		Id painted = Part(Register(FILE_TEXTURE, 0), 3), still, moving, far;
		ReadShadows(SHADOWS_GROUND, painted, still, moving, far);
		Id at = Value(OpVectorShuffle, m_vector[2], { coordinate, coordinate, 0, 1 });
		Id strength = Value(OpImageSampleExplicitLod, m_vector[4], { Load(m_strengthsType, m_strengths), at, 2, Float(0) });
		m_sunlit = Mix(Smaller(still, moving), painted, far);
		Relight(strength, m_sunlit, painted);
	}
	void ShadePainted()
	{
		Id still, moving, far;
		ReadShadows(SHADOWS_PAINTED, Float(1), still, moving, far);
		m_sunlit = Mix(Smaller(still, moving), Float(1), far);
		still = Single(OpFMul, still, Single(OpFSub, Float(1), far));
		Relight(Shadow(SUN), Smaller(still, moving), still);
	}
	// SHADOWS_EDGES, with OcclusionValues in the block
	void FadeEdges()
	{
		AddRows(4);
		Id type, depths = Sampler(SHADOW_SAMPLER, 0, type), place = GetScreenPlace(), volume = Shadow(0), scale = Shadow(3);
		Id at = Value(OpCompositeConstruct, m_vector[2], { Single(OpFMul, Part(place, 0), Part(scale, 2)), Single(OpFMul, Part(place, 1), Part(scale, 3)) });
		Id depth = Part(Value(OpImageSampleExplicitLod, m_vector[4], { Load(type, depths), at, 2, Float(0) }), 0);
		Id behind = Single(OpFDiv, Part(volume, 3), Single(OpFSub, depth, Part(volume, 2)));
		Id share = Single(OpFMul, Single(OpFSub, behind, Single(OpFDiv, Float(1), Part(place, 3))), Part(scale, 1));
		share = Call(FClamp, m_float, { share, Float(0), Float(1) });
		Id &color = Register(FILE_TEMP, 0), old = color;
		color = KeepAlpha(old, Math(OpFMul, old, Repeat(share)));
		m_result.m_numSamplers = SHADOW_SAMPLER + 1;
	}
	void KillUnless(Id passes)
	{
		Id fails = NewId(), end = NewId();
		Add(m_body, OpSelectionMerge, { end, 0 });
		Add(m_body, OpBranchConditional, { passes, end, fails });
		Add(m_body, OpLabel, { fails });
		Add(m_body, OpKill, {});
		Add(m_body, OpLabel, { end });
	}
	void LeaveHoles()
	{
		Id order = GetOrder(), place = GetScreenPlace();
		order = Single(OpFAdd, order, Call(Fract, m_float, { Single(OpFMul, Part(place, 2), Float(7919)) }));
		KillUnless(Value(OpFOrdGreaterThan, m_bool, { Part(Register(FILE_TEMP, 0), 3), Call(Fract, m_float, { order }) }));
	}

	SpirvShader Finish()
	{
		Id function = Type(OpTypeFunction, { m_void }), label = NewId();
		Words &words = m_result.m_words;
		words = { 0x07230203, 0x00010000, 0, m_numIds, 0 };
		Add(words, OpCapability, { 1 });										// Shader
		if (m_asksSize)
			Add(words, OpCapability, { 50 });									// ImageQuery
		Add(words, OpExtInstImport, { m_extended, 0x4c534c47, 0x6474732e, 0x3035342e, 0 });	// "GLSL.std.450"
		Add(words, OpMemoryModel, { 0, 1 });									// Logical, GLSL450
		Words entry = { m_pixel ? 4u : 0u, m_main, 0x6e69616d, 0 };				// "main"
		entry.insert(entry.end(), m_interface.begin(), m_interface.end());
		Add(words, OpEntryPoint, entry);
		if (m_pixel)
			Add(words, OpExecutionMode, { m_main, 7 });							// OriginUpperLeft
		words.insert(words.end(), m_decorations.begin(), m_decorations.end());
		words.insert(words.end(), m_globals.begin(), m_globals.end());
		Add(words, OpFunction, { m_void, m_main, 0, function });
		Add(words, OpLabel, { label });
		words.insert(words.end(), m_body.begin(), m_body.end());
		Add(words, OpFunctionEnd, {});
		return m_result;
	}

	bool m_pixel, m_asksSize = false;
	unsigned int m_cubes;
	SpirvShader m_result;
	Id m_numIds = 1;
	Words m_decorations, m_globals, m_body, m_interface;
	Id m_extended, m_void, m_bool, m_int, m_float, m_vector[5], m_vectorBool, m_main, m_zero, m_one, m_block, m_blockVector, m_port, m_address = 0;
	Id m_shadowBlock = 0, m_maps = 0, m_mapsType = 0, m_strengths = 0, m_strengthsType = 0, m_screenPlace = 0, m_place[3] = {}, m_sun = 0, m_bump = 0, m_dent = 0, m_rough = 0, m_view = 0, m_sunlit = 0;
	bool m_isPaint = false;
	Id m_samplers[NUM_SAMPLERS] = {}, m_samplerTypes[NUM_SAMPLERS] = {};
	std::map<Words, Id> m_types;
	std::map<std::pair<Id, Id>, Id> m_constants;
	std::map<std::pair<ShaderFile, int>, Id> m_registers;
};
}

SpirvShader WriteSpirvVertexShader(const ShaderCode &code)
{
	Writer writer(false, CountConstants(code), 0);
	writer.ReadVertex(&code);
	writer.WriteBody(code);
	writer.WriteVertex();
	return writer.Finish();
}

SpirvShader WriteSpirvScreenVertexShader()
{
	Writer w(false, 1, 0);
	w.ReadVertex(NULL);
	Id place = w.Register(FILE_INPUT, INPUT_POSITION), one = w.Float(1), two = w.Float(2), depth = w.Value(OpFDiv, w.m_float, { one, w.Part(place, 3) });
	Id x = w.Value(OpFMul, w.m_float, { w.Value(OpFMul, w.m_float, { w.Part(place, 0), w.Part(w.m_port, 0) }), two });
	Id y = w.Value(OpFMul, w.m_float, { w.Value(OpFMul, w.m_float, { w.Part(place, 1), w.Part(w.m_port, 1) }), two });
	x = w.Value(OpFMul, w.m_float, { w.Value(OpFSub, w.m_float, { x, one }), depth });
	y = w.Value(OpFMul, w.m_float, { w.Value(OpFSub, w.m_float, { one, y }), depth });
	Id z = w.Value(OpFMul, w.m_float, { w.Part(place, 2), depth });
	w.Register(FILE_POSITION, 0) = w.Value(OpCompositeConstruct, w.m_vector[4], { x, y, z, depth });
	w.Register(FILE_COLOR, 0) = w.Register(FILE_INPUT, INPUT_COLOR);
	w.Register(FILE_COORDINATE, 0) = w.Register(FILE_INPUT, INPUT_TEXCOORD0);
	w.Register(FILE_COORDINATE, 1) = w.Register(FILE_INPUT, INPUT_TEXCOORD1);
	w.WriteVertex();
	return w.Finish();
}

SpirvShader WriteSpirvPixelShader(const ShaderCode &code, unsigned int cubes, int function, int reference, int receiver, bool relief, int material, bool mirror)
{
	Writer writer(true, NUM_PIXEL_CONSTANTS, cubes);
	for (int i = 0; i < 6; i++)
		writer.Register(i < 2 ? FILE_INPUT : FILE_TEXTURE, i < 2 ? i : i - 2) = writer.Load(writer.m_vector[4], writer.Interface(writer.m_vector[4], Input, Location, i));
	Id coordinate = writer.Register(FILE_TEXTURE, 0);
	if (receiver && receiver < SHADOWS_EDGES)
		writer.StartShadows();
	if (receiver == SHADOWS_LIT)
		writer.LightSun();
	SurfaceShine shine = GetShine(code, cubes, function != 8, receiver, material);
	writer.m_isPaint = shine == SHINE_PAINT;
	Id normal = writer.Register(FILE_TEXTURE, 1);
	int surface = relief || shine == SHINE_FLAT ? GetReliefTexture(code, cubes, function != 8, receiver) : -1;
	if (surface >= 0)
		writer.AddRelief(surface, relief);
	writer.WriteBody(code);
	if (receiver == SHADOWS_SOFT)
		writer.LeaveHoles();
	else if (receiver == SHADOWS_EDGES)
		writer.FadeEdges();
	else if (receiver == SHADOWS_GROUND)
		writer.ShadeGround(coordinate);
	else if (receiver == SHADOWS_PAINTED)
		writer.ShadePainted();
	if (shine == SHINE_FLAT || shine == SHINE_ROUND)
		writer.Shine(g_materials[material - 1], mirror, normal);
	writer.WritePixel(function, reference);
	return writer.Finish();
}
