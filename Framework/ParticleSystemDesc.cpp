#include "ParticleSystemDesc.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

namespace
{
	constexpr auto PARTICLE_DIR = "../../assets/particles/";
	constexpr int PARTICLE_ASSET_VERSION = 1;

	using Json = nlohmann::ordered_json;

	constexpr const char* simulationSpaceNames[] = { "Local", "World" };
	constexpr const char* stopActionNames[] = { "None", "Destroy" };
	constexpr const char* shapeTypeNames[] = { "Point", "Circle", "Cone", "Box", "Edge" };
	constexpr const char* collisionModeNames[] = { "Bounce", "Spread", "Kill" };
	constexpr const char* renderShapeNames[] = { "Quad", "Circle" };
	constexpr const char* renderModeNames[] = { "Billboard", "Stretched" };
	constexpr const char* sheetModeNames[] = { "OverLifetime", "RandomFrame" };

	float Round3(const float v)
	{
		return std::round(v * 1000.f) / 1000.f;
	}

	// ------------------------------------------------------------------
	// One description of the file layout, used for both reading and writing,
	// so a field can never be saved under one name and loaded under another.
	// ------------------------------------------------------------------

	class JsonWriter
	{
	public:
		Json root = Json::object();

		template <typename Fn>
		void Group(const char* name, Fn&& fn)
		{
			Json* parent = current;
			Json group = Json::object();
			current = &group;
			fn();
			current = parent;
			(*current)[name] = std::move(group);
		}

		void Field(const char* name, const float& v) { (*current)[name] = Round3(v); }
		void Field(const char* name, const int& v) { (*current)[name] = v; }
		void Field(const char* name, const bool& v) { (*current)[name] = v; }
		void Field(const char* name, const uint32_t& v) { (*current)[name] = v; }
		void Field(const char* name, const std::string& v) { (*current)[name] = v; }

		void Field(const char* name, const DirectX::XMFLOAT2& v)
		{
			(*current)[name] = Json::array({ Round3(v.x), Round3(v.y) });
		}

		void Field(const char* name, const DirectX::XMFLOAT4& v)
		{
			(*current)[name] = Json::array({ Round3(v.x), Round3(v.y), Round3(v.z), Round3(v.w) });
		}

		void Field(const char* name, const MinMaxFloat& v)
		{
			if (v.isRandom)
			{
				(*current)[name] = Json::array({ Round3(v.min), Round3(v.max) });
			}
			else
			{
				(*current)[name] = Round3(v.min);
			}
		}

		void Field(const char* name, const ParticleCurve& v)
		{
			Json keys = Json::array();
			for (const auto& key : v.keys)
			{
				keys.push_back(Json::array({ Round3(key.time), Round3(key.value) }));
			}
			(*current)[name] = std::move(keys);
		}

		void Field(const char* name, const ParticleGradient& v)
		{
			Json keys = Json::array();
			for (const auto& key : v.keys)
			{
				keys.push_back(Json::array({
					Round3(key.time), Round3(key.color.x), Round3(key.color.y), Round3(key.color.z), Round3(key.color.w)
					}));
			}
			(*current)[name] = std::move(keys);
		}

		void Field(const char* name, const std::vector<ParticleBurst>& v)
		{
			Json bursts = Json::array();
			for (const auto& burst : v)
			{
				Json entry = Json::object();
				Json* parent = current;
				current = &entry;
				Field("time", burst.time);
				Field("count", burst.count);
				Field("cycles", burst.cycles);
				Field("interval", burst.interval);
				Field("probability", burst.probability);
				current = parent;
				bursts.push_back(std::move(entry));
			}
			(*current)[name] = std::move(bursts);
		}

		template <typename E, size_t N>
		void Enum(const char* name, const E& v, const char* const (&names)[N])
		{
			const size_t index = static_cast<size_t>(v);
			(*current)[name] = index < N ? names[index] : names[0];
		}

		// RenderLayer is stored as its number so new layers need no table here
		void Field(const char* name, const RenderLayer& v) { (*current)[name] = static_cast<int>(v); }

	private:
		Json* current = &root;
	};

	class JsonReader
	{
	public:
		explicit JsonReader(const Json& inRoot) : current(&inRoot)
		{
		}

		// missing groups / fields keep the default value, so old files keep loading
		template <typename Fn>
		void Group(const char* name, Fn&& fn)
		{
			const auto it = current->find(name);
			if (it == current->end() || !it->is_object())
			{
				return;
			}

			const Json* parent = current;
			current = &*it;
			fn();
			current = parent;
		}

		void Field(const char* name, float& v) { if (const Json* j = Find(name); j && j->is_number()) v = j->get<float>(); }
		void Field(const char* name, int& v) { if (const Json* j = Find(name); j && j->is_number()) v = j->get<int>(); }
		void Field(const char* name, bool& v) { if (const Json* j = Find(name); j && j->is_boolean()) v = j->get<bool>(); }
		void Field(const char* name, uint32_t& v) { if (const Json* j = Find(name); j && j->is_number()) v = j->get<uint32_t>(); }
		void Field(const char* name, std::string& v) { if (const Json* j = Find(name); j && j->is_string()) v = j->get<std::string>(); }

		void Field(const char* name, DirectX::XMFLOAT2& v)
		{
			float values[2];
			if (ReadNumbers(Find(name), values, 2))
			{
				v = { values[0], values[1] };
			}
		}

		void Field(const char* name, DirectX::XMFLOAT4& v)
		{
			float values[4];
			if (ReadNumbers(Find(name), values, 4))
			{
				v = { values[0], values[1], values[2], values[3] };
			}
		}

		void Field(const char* name, MinMaxFloat& v)
		{
			const Json* j = Find(name);
			if (!j)
			{
				return;
			}

			if (j->is_number())
			{
				v = MinMaxFloat(j->get<float>());
				return;
			}

			float values[2];
			if (ReadNumbers(j, values, 2))
			{
				v = MinMaxFloat(values[0], values[1]);
			}
		}

		void Field(const char* name, ParticleCurve& v)
		{
			const Json* j = Find(name);
			if (!j || !j->is_array())
			{
				return;
			}

			ParticleCurve curve;
			curve.keys.clear();
			for (const Json& key : *j)
			{
				float values[2];
				if (ReadNumbers(&key, values, 2))
				{
					curve.keys.push_back({ values[0], values[1] });
				}
			}

			if (!curve.keys.empty())
			{
				curve.Normalize();
				v = std::move(curve);
			}
		}

		void Field(const char* name, ParticleGradient& v)
		{
			const Json* j = Find(name);
			if (!j || !j->is_array())
			{
				return;
			}

			ParticleGradient gradient;
			gradient.keys.clear();
			for (const Json& key : *j)
			{
				float values[5];
				if (ReadNumbers(&key, values, 5))
				{
					gradient.keys.push_back({ values[0], { values[1], values[2], values[3], values[4] } });
				}
			}

			if (!gradient.keys.empty())
			{
				gradient.Normalize();
				v = std::move(gradient);
			}
		}

		void Field(const char* name, std::vector<ParticleBurst>& v)
		{
			const Json* j = Find(name);
			if (!j || !j->is_array())
			{
				return;
			}

			v.clear();
			for (const Json& entry : *j)
			{
				if (!entry.is_object())
				{
					continue;
				}

				ParticleBurst burst;
				const Json* parent = current;
				current = &entry;
				Field("time", burst.time);
				Field("count", burst.count);
				Field("cycles", burst.cycles);
				Field("interval", burst.interval);
				Field("probability", burst.probability);
				current = parent;
				v.push_back(burst);
			}
		}

		template <typename E, size_t N>
		void Enum(const char* name, E& v, const char* const (&names)[N])
		{
			const Json* j = Find(name);
			if (!j || !j->is_string())
			{
				return;
			}

			const std::string text = j->get<std::string>();
			for (size_t i = 0; i < N; i++)
			{
				if (text == names[i])
				{
					v = static_cast<E>(i);
					return;
				}
			}
		}

		void Field(const char* name, RenderLayer& v)
		{
			if (const Json* j = Find(name); j && j->is_number_integer())
			{
				v = static_cast<RenderLayer>(j->get<int>());
			}
		}

	private:
		const Json* Find(const char* name) const
		{
			const auto it = current->find(name);
			return it != current->end() ? &*it : nullptr;
		}

		static bool ReadNumbers(const Json* j, float* out, const size_t count)
		{
			if (!j || !j->is_array() || j->size() != count)
			{
				return false;
			}

			for (size_t i = 0; i < count; i++)
			{
				if (!(*j)[i].is_number())
				{
					return false;
				}
				out[i] = (*j)[i].get<float>();
			}
			return true;
		}

		const Json* current;
	};

	// DescT is ParticleSystemDesc or const ParticleSystemDesc
	template <typename Archive, typename DescT>
	void Serialize(Archive& ar, DescT& d)
	{
		ar.Group("main", [&]
			{
				ar.Field("duration", d.duration);
				ar.Field("looping", d.looping);
				ar.Field("prewarm", d.prewarm);
				ar.Field("startDelay", d.startDelay);
				ar.Field("startLifetime", d.startLifetime);
				ar.Field("startSpeed", d.startSpeed);
				ar.Field("startSize", d.startSize);
				ar.Field("startRotation", d.startRotation);
				ar.Field("startColor", d.startColor);
				ar.Field("startColor2", d.startColor2);
				ar.Field("randomStartColor", d.randomStartColor);
				ar.Field("gravityModifier", d.gravityModifier);
				ar.Enum("simulationSpace", d.simulationSpace, simulationSpaceNames);
				ar.Field("simulationSpeed", d.simulationSpeed);
				ar.Field("playOnAwake", d.playOnAwake);
				ar.Field("maxParticles", d.maxParticles);
				ar.Enum("stopAction", d.stopAction, stopActionNames);
				ar.Field("autoRandomSeed", d.autoRandomSeed);
				ar.Field("randomSeed", d.randomSeed);
			});

		ar.Group("emission", [&]
			{
				ar.Field("enabled", d.emissionEnabled);
				ar.Field("rateOverTime", d.rateOverTime);
				ar.Field("rateOverDistance", d.rateOverDistance);
				ar.Field("bursts", d.bursts);
			});

		ar.Group("shape", [&]
			{
				ar.Field("enabled", d.shapeEnabled);
				ar.Enum("type", d.shapeType, shapeTypeNames);
				ar.Field("radius", d.shapeRadius);
				ar.Field("radiusThickness", d.radiusThickness);
				ar.Field("angle", d.coneAngle);
				ar.Field("arc", d.arc);
				ar.Field("boxSize", d.boxSize);
				ar.Field("rotation", d.shapeRotation);
				ar.Field("offset", d.shapeOffset);
				ar.Field("randomizeDirection", d.randomizeDirection);
			});

		ar.Group("inheritVelocity", [&]
			{
				ar.Field("enabled", d.inheritVelocityEnabled);
				ar.Field("multiplier", d.inheritVelocity);
			});

		ar.Group("velocityOverLifetime", [&]
			{
				ar.Field("enabled", d.velocityEnabled);
				ar.Field("x", d.velocityX);
				ar.Field("y", d.velocityY);
			});

		ar.Group("limitVelocityOverLifetime", [&]
			{
				ar.Field("enabled", d.limitVelocityEnabled);
				ar.Field("speed", d.speedLimit);
				ar.Field("dampen", d.limitDampen);
				ar.Field("drag", d.drag);
			});

		ar.Group("colorOverLifetime", [&]
			{
				ar.Field("enabled", d.colorOverLifetimeEnabled);
				ar.Field("gradient", d.colorOverLifetime);
			});

		ar.Group("sizeOverLifetime", [&]
			{
				ar.Field("enabled", d.sizeOverLifetimeEnabled);
				ar.Field("curve", d.sizeOverLifetime);
			});

		ar.Group("rotationOverLifetime", [&]
			{
				ar.Field("enabled", d.rotationOverLifetimeEnabled);
				ar.Field("angularVelocity", d.angularVelocity);
			});

		ar.Group("erosionOverLifetime", [&]
			{
				ar.Field("enabled", d.erosionEnabled);
				ar.Field("curve", d.erosionOverLifetime);
				ar.Field("edge", d.erosionEdge);
				ar.Field("noiseScale", d.erosionNoiseScale);
			});

		ar.Group("collision", [&]
			{
				ar.Field("enabled", d.collisionEnabled);
				ar.Enum("mode", d.collisionMode, collisionModeNames);
				ar.Field("collidesWith", d.collidesWith);
				ar.Field("collideWithTriggers", d.collideWithTriggers);
				ar.Field("radiusScale", d.radiusScale);
				ar.Field("bounce", d.bounce);
				ar.Field("dampen", d.dampen);
				ar.Field("lifetimeLoss", d.lifetimeLoss);
				ar.Field("minKillSpeed", d.minKillSpeed);
				ar.Field("spreadAmount", d.spreadAmount);
				ar.Field("spreadTime", d.spreadTime);
				ar.Field("spreadFriction", d.spreadFriction);
				ar.Field("contactLifetime", d.contactLifetime);
				ar.Field("contactFadeWidth", d.contactFadeWidth);
			});

		ar.Group("textureSheetAnimation", [&]
			{
				ar.Field("enabled", d.textureSheetEnabled);
				ar.Field("tilesX", d.tilesX);
				ar.Field("tilesY", d.tilesY);
				ar.Enum("mode", d.sheetMode, sheetModeNames);
				ar.Field("cycles", d.sheetCycles);
			});

		ar.Group("renderer", [&]
			{
				ar.Field("texture", d.texturePath);
				ar.Enum("shape", d.renderShape, renderShapeNames);
				ar.Enum("renderMode", d.renderMode, renderModeNames);
				ar.Field("edgeFade", d.edgeFade);
				ar.Field("additive", d.additive);
				ar.Field("lengthScale", d.lengthScale);
				ar.Field("speedScale", d.speedScale);
				ar.Field("layer", d.renderLayer);
				ar.Field("sortOrder", d.sortOrder);
			});
	}

	// keeps values the simulation divides by / indexes with in a safe range
	void Sanitize(ParticleSystemDesc& d)
	{
		d.duration = std::max(d.duration, 0.01f);
		d.simulationSpeed = std::max(d.simulationSpeed, 0.f);
		d.maxParticles = std::max(d.maxParticles, 0);
		d.radiusThickness = std::clamp(d.radiusThickness, 0.f, 1.f);
		d.coneAngle = std::clamp(d.coneAngle, 0.f, 180.f);
		d.arc = std::clamp(d.arc, 0.f, 360.f);
		d.randomizeDirection = std::clamp(d.randomizeDirection, 0.f, 1.f);
		d.limitDampen = std::clamp(d.limitDampen, 0.f, 1.f);
		d.drag = std::max(d.drag, 0.f);
		d.erosionEdge = std::max(d.erosionEdge, 0.001f);
		d.radiusScale = std::max(d.radiusScale, 0.f);
		d.lifetimeLoss = std::clamp(d.lifetimeLoss, 0.f, 1.f);
		d.spreadTime = std::max(d.spreadTime, 0.001f);
		d.contactLifetime = std::max(d.contactLifetime, 0.001f);
		d.contactFadeWidth = std::max(d.contactFadeWidth, 0.f);
		d.tilesX = std::clamp(d.tilesX, 1, 64);
		d.tilesY = std::clamp(d.tilesY, 1, 64);
		d.edgeFade = std::clamp(d.edgeFade, 0.f, 1.f);
		d.additive = std::clamp(d.additive, 0.f, 1.f);

		for (ParticleBurst& burst : d.bursts)
		{
			burst.time = std::max(burst.time, 0.f);
			burst.cycles = std::max(burst.cycles, 0);
			burst.interval = std::max(burst.interval, 0.01f);
			burst.probability = std::clamp(burst.probability, 0.f, 1.f);
		}

		d.sizeOverLifetime.Normalize();
		d.erosionOverLifetime.Normalize();
		d.colorOverLifetime.Normalize();
	}

	DirectX::XMFLOAT4 Lerp(const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b, const float t)
	{
		return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t };
	}
}

// ---------------------------------------------------------------------------
// Curve / Gradient
// ---------------------------------------------------------------------------

float ParticleCurve::Evaluate(const float t) const
{
	if (keys.empty())
	{
		return 1.f;
	}

	if (t <= keys.front().time)
	{
		return keys.front().value;
	}

	for (size_t i = 1; i < keys.size(); i++)
	{
		if (t <= keys[i].time)
		{
			const Key& a = keys[i - 1];
			const Key& b = keys[i];
			const float span = b.time - a.time;
			const float local = span > 0.f ? (t - a.time) / span : 1.f;
			return a.value + (b.value - a.value) * local;
		}
	}

	return keys.back().value;
}

void ParticleCurve::Normalize()
{
	if (keys.empty())
	{
		keys = { { 0.f, 1.f }, { 1.f, 1.f } };
	}

	for (Key& key : keys)
	{
		key.time = std::clamp(key.time, 0.f, 1.f);
	}

	std::ranges::stable_sort(keys, {}, &Key::time);

	if (keys.size() > maxKeys)
	{
		keys.resize(maxKeys);
	}
}

ParticleCurve ParticleCurve::Constant(const float value)
{
	ParticleCurve curve;
	curve.keys = { { 0.f, value }, { 1.f, value } };
	return curve;
}

ParticleCurve ParticleCurve::Linear(const float from, const float to)
{
	ParticleCurve curve;
	curve.keys = { { 0.f, from }, { 1.f, to } };
	return curve;
}

DirectX::XMFLOAT4 ParticleGradient::Evaluate(const float t) const
{
	if (keys.empty())
	{
		return { 1.f, 1.f, 1.f, 1.f };
	}

	if (t <= keys.front().time)
	{
		return keys.front().color;
	}

	for (size_t i = 1; i < keys.size(); i++)
	{
		if (t <= keys[i].time)
		{
			const Key& a = keys[i - 1];
			const Key& b = keys[i];
			const float span = b.time - a.time;
			return Lerp(a.color, b.color, span > 0.f ? (t - a.time) / span : 1.f);
		}
	}

	return keys.back().color;
}

void ParticleGradient::Normalize()
{
	if (keys.empty())
	{
		keys = { { 0.f, { 1.f, 1.f, 1.f, 1.f } }, { 1.f, { 1.f, 1.f, 1.f, 1.f } } };
	}

	for (Key& key : keys)
	{
		key.time = std::clamp(key.time, 0.f, 1.f);
	}

	std::ranges::stable_sort(keys, {}, &Key::time);

	if (keys.size() > maxKeys)
	{
		keys.resize(maxKeys);
	}
}

// ---------------------------------------------------------------------------
// ParticleAssetLibrary
// ---------------------------------------------------------------------------

std::string ParticleAssetLibrary::GetPath(const std::string& name)
{
	return std::string(PARTICLE_DIR) + name + ".json";
}

bool ParticleAssetLibrary::ToJsonText(const ParticleSystemDesc& desc, std::string& outText)
{
	JsonWriter writer;
	writer.root["version"] = PARTICLE_ASSET_VERSION;
	Serialize(writer, desc);
	outText = writer.root.dump(2) + "\n";
	return true;
}

bool ParticleAssetLibrary::FromJsonText(const std::string& text, ParticleSystemDesc& outDesc, std::string* message)
{
	const Json root = Json::parse(text, nullptr, false);
	if (root.is_discarded() || !root.is_object())
	{
		if (message)
		{
			*message = "JSON の解析エラー";
		}
		return false;
	}

	ParticleSystemDesc desc;
	JsonReader reader(root);
	Serialize(reader, desc);
	Sanitize(desc);
	outDesc = std::move(desc);
	return true;
}

namespace
{
	bool ReadFile(const std::string& path, std::string& out)
	{
		std::ifstream in(std::filesystem::path(path), std::ios::binary);
		if (!in)
		{
			return false;
		}
		std::stringstream buffer;
		buffer << in.rdbuf();
		out = buffer.str();
		return true;
	}

	// write to a temp file first so a crash never leaves half an asset (same as SceneLayout)
	bool WriteFile(const std::string& pathText, const std::string& text, std::string* message)
	{
		const std::filesystem::path path(pathText);
		std::error_code errCode;
		std::filesystem::create_directories(path.parent_path(), errCode);

		std::filesystem::path tempPath = path;
		tempPath += ".tmp";
		{
			std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
			if (!out || !(out << text))
			{
				if (message)
				{
					*message = "保存失敗：" + path.string() + " に書き込めません";
				}
				return false;
			}
		}

		std::filesystem::rename(tempPath, path, errCode);
		if (errCode)
		{
			std::filesystem::remove(tempPath, errCode);
			if (message)
			{
				*message = "保存失敗：" + path.string() + " を置き換えられません";
			}
			return false;
		}

		if (message)
		{
			*message = "保存しました：" + path.string();
		}
		return true;
	}
}

std::shared_ptr<ParticleSystemDesc> ParticleAssetLibrary::Get(const std::string& name)
{
	if (const auto it = assets.find(name); it != assets.end())
	{
		return it->second;
	}

	auto desc = std::make_shared<ParticleSystemDesc>();
	std::string text;
	if (!name.empty() && ReadFile(GetPath(name), text))
	{
		FromJsonText(text, *desc);
	}

	assets.emplace(name, desc);
	return desc;
}

bool ParticleAssetLibrary::Reload(const std::string& name, std::string* message)
{
	std::string text;
	if (!ReadFile(GetPath(name), text))
	{
		if (message)
		{
			*message = "見つかりません：" + GetPath(name);
		}
		return false;
	}

	ParticleSystemDesc loaded;
	if (!FromJsonText(text, loaded, message))
	{
		return false;
	}

	// overwrite in place: every component keeps pointing at the same desc
	*Get(name) = std::move(loaded);
	if (message)
	{
		*message = "再読み込みしました：" + GetPath(name);
	}
	return true;
}

bool ParticleAssetLibrary::Save(const std::string& name, std::string* message)
{
	if (name.empty())
	{
		if (message)
		{
			*message = "保存失敗：アセット名がありません";
		}
		return false;
	}

	std::string text;
	ToJsonText(*Get(name), text);
	return WriteFile(GetPath(name), text, message);
}

bool ParticleAssetLibrary::SaveAs(const std::string& name, const ParticleSystemDesc& desc, std::string* message)
{
	if (name.empty())
	{
		if (message)
		{
			*message = "保存失敗：アセット名がありません";
		}
		return false;
	}

	std::string text;
	ToJsonText(desc, text);
	if (!WriteFile(GetPath(name), text, message))
	{
		return false;
	}

	*Get(name) = desc;
	return true;
}

bool ParticleAssetLibrary::Exists(const std::string& name) const
{
	std::error_code errCode;
	return std::filesystem::exists(std::filesystem::path(GetPath(name)), errCode);
}

std::vector<std::string> ParticleAssetLibrary::GetAssetNames() const
{
	std::vector<std::string> names;
	std::error_code errCode;
	for (const auto& entry : std::filesystem::directory_iterator(PARTICLE_DIR, errCode))
	{
		if (entry.is_regular_file() && entry.path().extension() == ".json")
		{
			names.push_back(entry.path().stem().string());
		}
	}

	std::ranges::sort(names);
	return names;
}
