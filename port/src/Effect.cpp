// Effects of D3DX: reads the texts in data/shader and gives their states to the device. Works with every backend.
//
// Understands what the files of the kind "pro" have: textures, constants of the type string, shaders as assembly and techniques whose passes
// set states. The kinds "emu" and "fix" are for cards without pixel shaders, they would need the texture stages of the device.
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <d3d9.h>
#include <d3dx9.h>
#include "Resources.h"
#include "ShaderCode.h"

namespace
{
enum StateKind { STATE_RENDER, STATE_SAMPLER, STATE_TEXTURE, STATE_VERTEX_SHADER, STATE_PIXEL_SHADER, STATE_VERTEX_CONSTANT, STATE_PIXEL_CONSTANT };
struct State
{
	StateKind m_kind;
	int m_type;			// D3DRS_ or D3DSAMP_
	int m_index;		// number in brackets
	DWORD m_value;
	float m_vector[4];
	std::string m_name;	// of the texture or shader
	void *m_place;		// where the map has it, so that nothing is looked for while drawing
};
struct SavedState { bool m_isSampler; int m_type, m_index; DWORD m_value; };
struct Pass { std::vector<State> m_states; };

struct Name { const char *m_name; int m_value; };
const Name s_renderStates[] =
{
	{ "alphablendenable", D3DRS_ALPHABLENDENABLE }, { "alphatestenable", D3DRS_ALPHATESTENABLE }, { "alpharef", D3DRS_ALPHAREF },
	{ "alphafunc", D3DRS_ALPHAFUNC }, { "srcblend", D3DRS_SRCBLEND }, { "destblend", D3DRS_DESTBLEND }, { "cullmode", D3DRS_CULLMODE },
	{ "zenable", D3DRS_ZENABLE }, { "zwriteenable", D3DRS_ZWRITEENABLE }, { "zfunc", D3DRS_ZFUNC }, { "depthbias", D3DRS_DEPTHBIAS }
};
const Name s_samplerStates[] =
{
	{ "addressu", D3DSAMP_ADDRESSU }, { "addressv", D3DSAMP_ADDRESSV }, { "addressw", D3DSAMP_ADDRESSW }, { "minfilter", D3DSAMP_MINFILTER },
	{ "magfilter", D3DSAMP_MAGFILTER }, { "mipfilter", D3DSAMP_MIPFILTER }, { "maxanisotropy", D3DSAMP_MAXANISOTROPY }
};
const Name s_blends[] =
{
	{ "zero", 1 }, { "one", 2 }, { "srccolor", 3 }, { "invsrccolor", 4 }, { "srcalpha", 5 }, { "invsrcalpha", 6 }, { "destalpha", 7 },
	{ "invdestalpha", 8 }, { "destcolor", 9 }, { "invdestcolor", 10 }
};
const Name s_functions[] =
{
	{ "never", 1 }, { "less", 2 }, { "equal", 3 }, { "lessequal", 4 }, { "greater", 5 }, { "notequal", 6 }, { "greaterequal", 7 }, { "always", 8 }
};
const Name s_culling[] = { { "none", 1 }, { "cw", 2 }, { "ccw", 3 } };
const Name s_addresses[] = { { "wrap", 1 }, { "mirror", 2 }, { "clamp", 3 } };
const Name s_filters[] = { { "none", 0 }, { "point", 1 }, { "linear", 2 }, { "anisotropic", 3 } };

template <int N> bool Find(const Name (&names)[N], const std::string &name, int &value)
{
	for (const Name &entry : names)
	{
		if (name == entry.m_name)
		{
			value = entry.m_value;
			return true;
		}
	}
	return false;
}

struct Reader
{
	explicit Reader(const std::string &text) : m_text(text) {}

	void Skip()
	{
		while (m_place < m_text.size())
		{
			if (isspace((unsigned char)m_text[m_place]))
				m_place++;
			else if (m_text.compare(m_place, 2, "//") == 0)
				m_place = min(m_text.find('\n', m_place), m_text.size());
			else if (m_text.compare(m_place, 2, "/*") == 0)
				m_place = min(m_text.find("*/", m_place + 2), m_text.size() - 2) + 2;
			else
				break;
		}
	}
	bool AtEnd() { Skip(); return m_place >= m_text.size(); }
	bool Take(char c)
	{
		Skip();
		if (m_place >= m_text.size() || m_text[m_place] != c)
			return false;
		m_place++;
		return true;
	}
	std::string ReadWord()
	{
		Skip();
		size_t start = m_place;
		while (m_place < m_text.size() && (isalnum((unsigned char)m_text[m_place]) || m_text[m_place] == '_'))
			m_place++;
		return m_text.substr(start, m_place - start);
	}
	static std::string Lower(std::string word)
	{
		for (char &c : word)
			c = tolower((unsigned char)c);
		return word;
	}
	bool ReadFloat(float &value)
	{
		Skip();
		char *end;
		value = strtof(m_text.c_str() + m_place, &end);
		size_t place = end - m_text.c_str();
		if (place == m_place)
			return false;
		m_place = place;
		if (m_place < m_text.size() && (m_text[m_place] == 'f' || m_text[m_place] == 'F'))
			m_place++;
		return true;
	}
	// What stands between { and }, there are no other braces in assembly
	bool ReadBlock(std::string &block)
	{
		if (!Take('{'))
			return false;
		size_t end = m_text.find('}', m_place);
		if (end == std::string::npos)
			return false;
		block = m_text.substr(m_place, end - m_place);
		m_place = end + 1;
		return true;
	}
	std::string GetPlace() const { return "line " + std::to_string(1 + std::count(m_text.begin(), m_text.begin() + min(m_place, m_text.size()), '\n')); }

	const std::string &m_text;
	size_t m_place = 0;
};

struct Buffer : Counted<ID3DXBuffer>
{
	explicit Buffer(const std::string &text) : m_text(text) {}
	LPVOID GetBufferPointer() { return &m_text[0]; }
	DWORD GetBufferSize() { return m_text.size() + 1; }
	std::string m_text;
};

struct Effect : Counted<ID3DXEffect>
{
	explicit Effect(IDirect3DDevice9 *device) : m_device(device) {}
	~Effect()
	{
		for (auto &texture : m_textures)
		{
			if (texture.second)
				texture.second->Release();
		}
		for (auto &shader : m_vertexShaders)
			shader.second->Release();
		for (auto &shader : m_pixelShaders)
			shader.second->Release();
	}

	bool Read(const std::string &text, std::string &error)
	{
		Reader reader(text);
		while (!reader.AtEnd())
		{
			if (!ReadDeclaration(reader, error))
			{
				error = reader.GetPlace() + ": " + (error.empty() ? "unknown declaration" : error);
				return false;
			}
		}
		if (m_passes.empty())
			error = "no technique";
		return !m_passes.empty();
	}
	bool ReadDeclaration(Reader &reader, std::string &error)
	{
		std::string type = Reader::Lower(reader.ReadWord());
		if (type == "const")
			type = Reader::Lower(reader.ReadWord());
		std::string name = reader.ReadWord();
		if (type == "texture")
		{
			m_textures[name] = NULL;
			return reader.Take(';');
		}
		if (type == "string")
		{
			if (!reader.Take('=') || !reader.Take('"'))
				return false;
			size_t end = reader.m_text.find('"', reader.m_place);
			if (end == std::string::npos)
				return false;
			m_strings[name] = reader.m_text.substr(reader.m_place, end - reader.m_place);
			reader.m_place = end + 1;
			return reader.Take(';');
		}
		if (type == "vertexshader" || type == "pixelshader")
		{
			std::string block;
			if (!reader.Take('='))
				return false;
			std::string word = Reader::Lower(reader.ReadWord());
			if (word == "decl")
			{
				// The format of the vertices comes from the game, this one is a leftover of Direct3D 8
				if (!reader.ReadBlock(block))
					return false;
				word = Reader::Lower(reader.ReadWord());
			}
			ShaderCode code;
			if (word != "asm" || !reader.ReadBlock(block) || !reader.Take(';') || !code.Parse(block, error))
				return false;
			if (code.m_pixel != (type == "pixelshader"))
				return false;
			if (code.m_pixel)
				return SUCCEEDED(m_device->CreatePixelShader(code, &m_pixelShaders[name]));
			return SUCCEEDED(m_device->CreateVertexShader(code, &m_vertexShaders[name]));
		}
		if (type != "technique" || !reader.Take('{'))
			return false;
		bool first = m_passes.empty();	// the game takes the first technique that the card can do, which is the first one here
		while (!reader.Take('}'))
		{
			if (Reader::Lower(reader.ReadWord()) != "pass")
				return false;
			reader.ReadWord();
			if (!reader.Take('{'))
				return false;
			Pass pass;
			while (!reader.Take('}'))
			{
				if (!ReadState(reader, pass, error))
					return false;
			}
			if (first)
				m_passes.push_back(pass);
		}
		return true;
	}
	bool ReadState(Reader &reader, Pass &pass, std::string &error)
	{
		State state = {};
		std::string name = Reader::Lower(reader.ReadWord());
		error = "cannot read the state " + name;
		if (name.empty())
			return false;
		if (reader.Take('['))
		{
			float index;
			if (!reader.ReadFloat(index) || !reader.Take(']'))
				return false;
			state.m_index = (int)index;
		}
		if (!reader.Take('='))
			return false;
		bool known = true;
		if (name == "vertexshader" || name == "pixelshader" || name == "texture")
		{
			state.m_kind = name[0] == 'v' ? STATE_VERTEX_SHADER : name[0] == 'p' ? STATE_PIXEL_SHADER : STATE_TEXTURE;
			if (!reader.Take('<'))
				return false;
			state.m_name = reader.ReadWord();
			if (!reader.Take('>') || !(state.m_kind == STATE_VERTEX_SHADER ? m_vertexShaders.count(state.m_name)
				: state.m_kind == STATE_PIXEL_SHADER ? m_pixelShaders.count(state.m_name) : m_textures.count(state.m_name)))
				return false;
			switch (state.m_kind)
			{
			case STATE_VERTEX_SHADER: state.m_place = &m_vertexShaders[state.m_name]; break;
			case STATE_PIXEL_SHADER: state.m_place = &m_pixelShaders[state.m_name]; break;
			default: state.m_place = &m_textures[state.m_name]; break;
			}
		}
		else if (name == "vertexshaderconstantf" || name == "pixelshaderconstantf")
		{
			state.m_kind = name[0] == 'v' ? STATE_VERTEX_CONSTANT : STATE_PIXEL_CONSTANT;
			if (Reader::Lower(reader.ReadWord()) != "float4" || !reader.Take('('))
				return false;
			for (int i = 0; i < 4; i++)
			{
				if ((i && !reader.Take(',')) || !reader.ReadFloat(state.m_vector[i]))
					return false;
			}
			if (!reader.Take(')'))
				return false;
		}
		else
		{
			if (Find(s_renderStates, name, state.m_type))
				state.m_kind = STATE_RENDER;
			else if (Find(s_samplerStates, name, state.m_type))
				state.m_kind = STATE_SAMPLER;
			else
				known = false;	// "Zbias" in an effect that no list names
			reader.Skip();
			int value = 0;
			if (isdigit((unsigned char)reader.m_text[reader.m_place]))
			{
				float number;
				reader.ReadFloat(number);
				value = (int)number;
				if (state.m_kind == STATE_RENDER && state.m_type == D3DRS_DEPTHBIAS)
					memcpy(&value, &number, sizeof(value));
			}
			else
			{
				std::string word = Reader::Lower(reader.ReadWord());
				bool found = word == "true" || word == "false";
				if (found)
					value = word == "true";
				else if (state.m_kind == STATE_SAMPLER)
					found = Find(s_addresses, word, value) || Find(s_filters, word, value);
				else
					found = state.m_type == D3DRS_CULLMODE ? Find(s_culling, word, value) : Find(s_blends, word, value) || Find(s_functions, word, value);
				if (known && !found)
					return false;
			}
			state.m_value = value;
		}
		if (!reader.Take(';'))
			return false;
		if (known)
			pass.m_states.push_back(state);
		error.clear();
		return true;
	}

	// The address of the name in the map is the handle
	D3DXHANDLE GetParameterByName(D3DXHANDLE, LPCSTR name)
	{
		auto texture = m_textures.find(name);
		if (texture != m_textures.end())
			return texture->first.c_str();
		auto string = m_strings.find(name);
		return string != m_strings.end() ? string->first.c_str() : NULL;
	}
	HRESULT GetTechniqueDesc(D3DXHANDLE, D3DXTECHNIQUE_DESC *desc) { desc->Name = "T0"; desc->Passes = m_passes.size(); desc->Annotations = 0; return D3D_OK; }
	HRESULT FindNextValidTechnique(D3DXHANDLE, D3DXHANDLE *next) { *next = "T0"; return D3D_OK; }
	HRESULT SetTechnique(D3DXHANDLE) { return D3D_OK; }
	HRESULT SetInt(D3DXHANDLE, INT) { return D3DERR_INVALIDCALL; }		// no effect of the game has numbers as parameters
	HRESULT GetInt(D3DXHANDLE, INT *) { return D3DERR_INVALIDCALL; }
	HRESULT SetFloat(D3DXHANDLE, FLOAT) { return D3DERR_INVALIDCALL; }
	HRESULT SetVector(D3DXHANDLE, const D3DXVECTOR4 *) { return D3DERR_INVALIDCALL; }
	HRESULT SetMatrix(D3DXHANDLE, const D3DXMATRIX *) { return D3DERR_INVALIDCALL; }
	HRESULT GetString(D3DXHANDLE name, LPCSTR *value)
	{
		auto found = name ? m_strings.find(name) : m_strings.end();
		if (found == m_strings.end())
			return D3DERR_INVALIDCALL;
		*value = found->second.c_str();
		return D3D_OK;
	}
	HRESULT SetTexture(D3DXHANDLE name, IDirect3DBaseTexture9 *value)
	{
		// Mostly it is a handle, and there are few textures
		auto found = m_textures.begin();
		while (found != m_textures.end() && found->first.c_str() != name)
			++found;
		if (found == m_textures.end() && name)
			found = m_textures.find(name);
		if (found == m_textures.end())
			return D3DERR_INVALIDCALL;
		if (value)
			value->AddRef();
		if (found->second)
			found->second->Release();
		found->second = value;
		return D3D_OK;
	}

	// The game asks D3DX to keep all states but shaders and constants, so End brings back what the passes change. The textures stay:
	// nothing is drawn without an effect, and each one sets its own
	HRESULT Begin(UINT *passes, DWORD)
	{
		*passes = m_passes.size();
		m_saved.clear();
		for (const Pass &pass : m_passes)
		{
			for (const State &state : pass.m_states)
			{
				SavedState saved = { state.m_kind == STATE_SAMPLER, state.m_type, state.m_index, 0 };
				if (state.m_kind == STATE_RENDER)
					m_device->GetRenderState((D3DRENDERSTATETYPE)state.m_type, &saved.m_value);
				else if (state.m_kind == STATE_SAMPLER)
					m_device->GetSamplerState(state.m_index, (D3DSAMPLERSTATETYPE)state.m_type, &saved.m_value);
				else
					continue;
				m_saved.push_back(saved);
			}
		}
		return D3D_OK;
	}
	HRESULT BeginPass(UINT pass)
	{
		if (pass >= m_passes.size())
			return D3DERR_INVALIDCALL;
		for (const State &state : m_passes[pass].m_states)
			Apply(state);
		return D3D_OK;
	}
	HRESULT EndPass() { return D3D_OK; }
	HRESULT End()
	{
		for (const SavedState &state : m_saved)
		{
			if (state.m_isSampler)
				m_device->SetSamplerState(state.m_index, (D3DSAMPLERSTATETYPE)state.m_type, state.m_value);
			else
				m_device->SetRenderState((D3DRENDERSTATETYPE)state.m_type, state.m_value);
		}
		return D3D_OK;
	}
	HRESULT OnLostDevice() { return D3D_OK; }
	HRESULT OnResetDevice() { return D3D_OK; }

	void Apply(const State &state)
	{
		switch (state.m_kind)
		{
		case STATE_RENDER: m_device->SetRenderState((D3DRENDERSTATETYPE)state.m_type, state.m_value); break;
		case STATE_SAMPLER: m_device->SetSamplerState(state.m_index, (D3DSAMPLERSTATETYPE)state.m_type, state.m_value); break;
		case STATE_TEXTURE: m_device->SetTexture(state.m_index, *(IDirect3DBaseTexture9 **)state.m_place); break;
		case STATE_VERTEX_SHADER: m_device->SetVertexShader(*(IDirect3DVertexShader9 **)state.m_place); break;
		case STATE_PIXEL_SHADER: m_device->SetPixelShader(*(IDirect3DPixelShader9 **)state.m_place); break;
		case STATE_VERTEX_CONSTANT: m_device->SetVertexShaderConstantF(state.m_index, state.m_vector, 1); break;
		case STATE_PIXEL_CONSTANT: m_device->SetPixelShaderConstantF(state.m_index, state.m_vector, 1); break;
		}
	}

	IDirect3DDevice9 *m_device;
	std::map<std::string, IDirect3DBaseTexture9 *> m_textures;
	std::map<std::string, std::string> m_strings;
	std::map<std::string, IDirect3DVertexShader9 *> m_vertexShaders;
	std::map<std::string, IDirect3DPixelShader9 *> m_pixelShaders;
	std::vector<Pass> m_passes;
	std::vector<SavedState> m_saved;
};
}

extern "C" HRESULT D3DXCreateEffect(IDirect3DDevice9 *device, LPCVOID data, UINT size, const D3DXMACRO *, ID3DXInclude *, DWORD, ID3DXEffectPool *, ID3DXEffect **effect,
	ID3DXBuffer **errors)
{
	Effect *created = new Effect(device);
	std::string error;
	*errors = NULL;
	if (!created->Read(std::string((const char *)data, size), error))
	{
		fprintf(stderr, "effect: %s\n", error.c_str());
		*errors = new Buffer(error);
		created->Release();
		return D3DERR_INVALIDCALL;
	}
	*effect = created;
	return D3D_OK;
}
