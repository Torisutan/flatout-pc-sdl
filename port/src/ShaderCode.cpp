#include <string.h>
#include "ShaderCode.h"

namespace
{
struct Operation { const char *m_name; ShaderOp m_op; int m_numSources; int m_rows; };	// rows: of a matrix, one instruction for each
const Operation s_operations[] =
{
	{ "mov", OP_MOV, 1, 0 }, { "add", OP_ADD, 2, 0 }, { "sub", OP_SUB, 2, 0 }, { "mul", OP_MUL, 2, 0 }, { "mad", OP_MAD, 3, 0 },
	{ "dp3", OP_DP3, 2, 0 }, { "dp4", OP_DP4, 2, 0 }, { "min", OP_MIN, 2, 0 }, { "max", OP_MAX, 2, 0 }, { "slt", OP_SLT, 2, 0 },
	{ "sge", OP_SGE, 2, 0 }, { "rcp", OP_RCP, 1, 0 }, { "rsq", OP_RSQ, 1, 0 }, { "lrp", OP_LRP, 3, 0 }, { "tex", OP_TEX, 0, 0 },
	{ "m4x4", OP_DP4, 2, 4 }, { "m4x3", OP_DP4, 2, 3 }, { "m3x3", OP_DP3, 2, 3 }, { "m3x4", OP_DP3, 2, 4 }, { "m3x2", OP_DP3, 2, 2 }
};

int FindComponent(char c)
{
	const char *names = "xyzwrgba";
	const char *found = c ? strchr(names, c) : NULL;
	return found ? (found - names) & 3 : -1;
}

std::string RemoveComments(const std::string &text)
{
	std::string result;
	for (size_t i = 0; i < text.size(); i++)
	{
		if (text.compare(i, 2, "/*") == 0)
		{
			size_t end = text.find("*/", i + 2);
			for (size_t k = i; k < end && k < text.size(); k++)
				result += text[k] == '\n' ? "\n" : "";
			if (end == std::string::npos)
				break;
			i = end + 1;
		}
		else if (text[i] == ';' || text.compare(i, 2, "//") == 0)
		{
			i = text.find('\n', i);
			if (i == std::string::npos)
				break;
			result += '\n';
		}
		else
			result += tolower((unsigned char)text[i]);
	}
	return result;
}

// Reads one line
struct Line
{
	const char *m_next;
	int m_inputs[16];

	void Skip() { while (isspace((unsigned char)*m_next)) m_next++; }
	bool Take(char c)
	{
		Skip();
		if (*m_next != c)
			return false;
		m_next++;
		return true;
	}
	int ReadNumber()
	{
		int number = 0;
		while (isdigit((unsigned char)*m_next))
			number = number * 10 + *m_next++ - '0';
		return number;
	}
	std::string ReadWord()
	{
		Skip();
		std::string word;
		while (isalnum((unsigned char)*m_next) || *m_next == '_')
			word += *m_next++;
		return word;
	}
	bool ReadRegister(bool pixel, ShaderFile &file, int &index, bool &relative, std::string &suffix)
	{
		Skip();
		relative = false;
		std::string name;
		while (isalpha((unsigned char)*m_next))
			name += *m_next++;
		if (name == "opos")
			file = FILE_POSITION;
		else if (name == "od")
			file = FILE_COLOR;
		else if (name == "ot")
			file = FILE_COORDINATE;
		else if (name == "r")
			file = FILE_TEMP;
		else if (name == "v")
			file = FILE_INPUT;
		else if (name == "c")
			file = FILE_CONSTANT;
		else if (name == "a")
			file = FILE_ADDRESS;
		else if (name == "t")
			file = FILE_TEXTURE;
		else
			return false;
		index = 0;
		if (file == FILE_CONSTANT && Take('['))
		{
			// c[a0.x + 37], c[37 + a0.x] or c[37]
			do
			{
				Skip();
				if (*m_next == 'a')
				{
					relative = true;
					while (isalnum((unsigned char)*m_next) || *m_next == '.')
						m_next++;
				}
				else if (isdigit((unsigned char)*m_next))
					index += ReadNumber();
				else
					return false;
			}
			while (Take('+'));
			if (!Take(']'))
				return false;
		}
		else if (file != FILE_POSITION)
		{
			if (!isdigit((unsigned char)*m_next))
				return false;
			index = ReadNumber();
		}
		if (file == FILE_INPUT && !pixel)
		{
			if (index >= 16 || m_inputs[index] < 0)
				return false;
			index = m_inputs[index];
		}
		static const int sizes[2][8] = { { 12, NUM_INPUTS, 256, 1, 0, 1, 2, 8 }, { 2, 2, 8, 0, 4, 0, 0, 0 } };
		if (index >= sizes[pixel][file])
			return false;
		suffix.clear();
		if (*m_next == '_')
		{
			m_next++;
			while (isalnum((unsigned char)*m_next))
				suffix += *m_next++;
		}
		return true;
	}
	bool ReadSource(bool pixel, ShaderSource &source)
	{
		Skip();
		if (*m_next == '1')
		{
			m_next++;
			if (!Take('-'))
				return false;
			source.m_modifier = MODIFIER_INVERT;
		}
		else
			source.m_negative = Take('-');
		std::string suffix;
		if (!ReadRegister(pixel, source.m_file, source.m_index, source.m_relative, suffix))
			return false;
		if (suffix == "bias")
			source.m_modifier = MODIFIER_BIAS;
		else if (suffix == "bx2")
			source.m_modifier = MODIFIER_BX2;
		else if (!suffix.empty())
			return false;
		if (*m_next == '.')
		{
			m_next++;
			int count = 0;
			for (; count < 4 && FindComponent(*m_next) >= 0; count++)
				source.m_swizzle[count] = FindComponent(*m_next++);
			if (!count)
				return false;
			// a pixel shader can only repeat the alpha value or take all as they are, .rgb is the latter
			if (pixel && count > 1)
			{
				for (int i = 0; i < 4; i++)
					source.m_swizzle[i] = i;
			}
			else
			{
				for (int i = count; i < 4; i++)
					source.m_swizzle[i] = source.m_swizzle[count - 1];
			}
		}
		return true;
	}
};

const Operation *FindOperation(const std::string &name)
{
	for (const Operation &operation : s_operations)
	{
		if (name == operation.m_name)
			return &operation;
	}
	return NULL;
}
}

bool ShaderCode::Parse(const std::string &text, std::string &error)
{
	std::string clean = RemoveComments(text);
	bool started = false;
	Line line;
	// Without declarations, the numbers that all effects of the game use
	static const int inputs[5] = { INPUT_POSITION, INPUT_NORMAL, INPUT_COLOR, INPUT_TEXCOORD0, INPUT_TEXCOORD1 };
	for (int i = 0; i < 16; i++)
		line.m_inputs[i] = i < 5 ? inputs[i] : -1;
	for (size_t start = 0; start < clean.size();)
	{
		size_t end = clean.find('\n', start);
		if (end == std::string::npos)
			end = clean.size();
		std::string content = clean.substr(start, end - start);
		start = end + 1;
		line.m_next = content.c_str();
		line.Skip();
		if (!*line.m_next)
			continue;
		error = "cannot read \"" + content + "\"";
		if (!started)
		{
			std::string version(line.m_next, strcspn(line.m_next, " \t\r"));
			if (version != "vs.1.1" && version != "ps.1.1" && version != "vs_1_1" && version != "ps_1_1")
				return false;
			m_pixel = version[0] == 'p';
			started = true;
			continue;
		}
		ShaderInstruction instruction;
		instruction.m_paired = line.Take('+');
		std::string name = line.ReadWord();
		if (name.compare(0, 4, "dcl_") == 0)
		{
			int input = name == "dcl_position" || name == "dcl_position0" ? INPUT_POSITION : name == "dcl_normal" || name == "dcl_normal0" ? INPUT_NORMAL
				: name == "dcl_color" || name == "dcl_color0" ? INPUT_COLOR : name == "dcl_texcoord" || name == "dcl_texcoord0" ? INPUT_TEXCOORD0
				: name == "dcl_texcoord1" ? INPUT_TEXCOORD1 : -1;
			if (input < 0 || !line.Take('v'))
				return false;
			int index = line.ReadNumber();
			if (index >= 16)
				return false;
			line.m_inputs[index] = input;
			continue;
		}
		// name_x2_sat
		size_t part = name.find('_');
		std::string base = name.substr(0, part);
		while (part != std::string::npos)
		{
			size_t next = name.find('_', part + 1);
			std::string modifier = name.substr(part + 1, next == std::string::npos ? next : next - part - 1);
			if (modifier == "sat")
				instruction.m_saturate = true;
			else if (modifier == "x2" || modifier == "x4")
				instruction.m_shift = modifier[1] == '2' ? 1 : 2;
			else if (modifier == "d2")
				instruction.m_shift = -1;
			else
				return false;
			part = next;
		}
		const Operation *operation = FindOperation(base);
		if (!operation)
			return false;
		instruction.m_op = operation->m_op;
		instruction.m_numSources = operation->m_numSources;
		bool relative;
		std::string suffix;
		if (!line.ReadRegister(m_pixel, instruction.m_file, instruction.m_index, relative, suffix) || relative || !suffix.empty())
			return false;
		if (*line.m_next == '.')
		{
			line.m_next++;
			instruction.m_mask = 0;
			for (int component; (component = FindComponent(*line.m_next)) >= 0; line.m_next++)
				instruction.m_mask |= 1 << component;
		}
		for (int i = 0; i < instruction.m_numSources; i++)
		{
			if (!line.Take(',') || !line.ReadSource(m_pixel, instruction.m_sources[i]))
				return false;
		}
		line.Skip();
		if (*line.m_next || !instruction.m_mask)
			return false;
		if (operation->m_rows)
		{
			// The rows are read before the result is written, which no single instruction can show
			const ShaderSource &vector = instruction.m_sources[0];
			if (vector.m_file == instruction.m_file && vector.m_index == instruction.m_index)
				return false;
			int mask = instruction.m_mask;
			for (int row = 0; row < operation->m_rows; row++)
			{
				instruction.m_mask = mask & 1 << row;
				if (instruction.m_mask)
					m_instructions.push_back(instruction);
				instruction.m_sources[1].m_index++;
			}
		}
		else
			m_instructions.push_back(instruction);
	}
	if (!started)
		error = "no version";
	else
		error.clear();
	return started;
}
