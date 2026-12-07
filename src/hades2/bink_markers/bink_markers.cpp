#include "bink_markers.hpp"

#include "hades2/pdb_symbol_map.hpp"
#include "hooks/hooking.hpp"
#include "string/string.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace big::hades::bink_markers
{
	namespace
	{
		enum class FrameDataOverride
		{
			Inherit,
			Clear,
			File,
		};

		struct AnimationFrameDataBinding
		{
			std::uint32_t parent_id;
			FrameDataOverride override_type;
			std::string file_name;
		};

		struct NfcdConfigDataView;

		struct SgdContextView
		{
			NfcdConfigDataView* data;
		};

		struct Vector2View
		{
			float x;
			float y;
		};

		struct MarkerTrack
		{
			std::int32_t begin_frame;
			std::int32_t render_width;
			std::int32_t render_height;
			std::vector<Vector2View> points;
		};

		using FrameDataSet = std::unordered_map<std::uint32_t, MarkerTrack>;

		struct MarkerFrameData
		{
			Vector2View point;
			std::int32_t render_width;
			std::int32_t render_height;
		};

		class BinaryReader
		{
		public:
			explicit BinaryReader(std::span<const std::byte> data) :
			    m_data(data)
			{
			}

			template<typename T>
			bool read(T& value)
			{
				return read_bytes(&value, sizeof(T));
			}

			template<typename T>
			bool read(std::vector<T>& values, std::size_t count)
			{
				if (count > remaining() / sizeof(T))
				{
					return false;
				}

				values.resize(count);
				return read_bytes(values.data(), count * sizeof(T));
			}

			bool read_string(std::uint32_t length, std::string& value)
			{
				if (length > remaining())
				{
					return false;
				}

				value.resize(length);
				return read_bytes(value.data(), length);
			}

			std::size_t remaining() const
			{
				return m_data.size() - m_offset;
			}

		private:
			bool read_bytes(void* destination, std::size_t byte_count)
			{
				if (byte_count > remaining())
				{
					return false;
				}

				if (byte_count != 0)
				{
					std::memcpy(destination, m_data.data() + m_offset, byte_count);
				}
				m_offset += byte_count;
				return true;
			}

			std::span<const std::byte> m_data;
			std::size_t m_offset = 0;
		};

		struct AnimationView;

		using StringInternFn = std::uint32_t(const char*, std::uint64_t);
		using NfcdObjectLookupFn = std::int32_t(NfcdConfigDataView*, std::int32_t, const char*);
		using NfcdToStringFn = const char*(NfcdConfigDataView*, std::int32_t);
		using MarkerVectorFn = Vector2View*(AnimationView*, Vector2View*, std::uint32_t);
		using MarkerExistsFn = bool(AnimationView*, std::uint32_t);
		using GetDrawScaleFn = float(AnimationView*);
		using GetFileNumFn   = std::int32_t(AnimationView*);
		using GetDrawAngleFn = float(AnimationView*);
		using GetZLocationFn = float(const void*);

		std::unordered_map<std::string, FrameDataSet> g_frame_data_sets;
		std::unordered_map<std::uint32_t, AnimationFrameDataBinding> g_animation_frame_data;
		StringInternFn* g_string_intern;
		NfcdObjectLookupFn* g_nfcd_object_lookup;
		NfcdToStringFn* g_nfcd_to_string;
		MarkerVectorFn* g_original_marker_offset;
		MarkerExistsFn* g_original_marker_exists;
		MarkerVectorFn* g_original_marker_location;
		GetFileNumFn* g_get_file_num;
		GetDrawAngleFn* g_get_draw_angle;
		GetZLocationFn* g_get_z_location;

		constexpr std::size_t kMarkerOffsetVtableSlot   = 0x1'08 / sizeof(void*);
		constexpr std::size_t kMarkerExistsVtableSlot   = 0x1'10 / sizeof(void*);
		constexpr std::size_t kMarkerLocationVtableSlot = 0x1'18 / sizeof(void*);
		constexpr std::size_t kDrawScaleVtableSlot      = 0xC8 / sizeof(void*);
		constexpr float kIsometricZRatio                = 0.8660253882408142f;

		struct BodyComponentView
		{
			std::byte pad_000[0x40];
			float mScale;
		};

		static_assert(offsetof(BodyComponentView, mScale) == 0x40);

		struct AnimationDataView
		{
			std::byte pad_000[0x08];
			std::uint32_t mName;
		};

		static_assert(offsetof(AnimationDataView, mName) == 0x08);

		struct AnimationView
		{
			void** pVtable;
			std::byte pad_008[0x68];
			Vector2View mOffset;
			std::byte pad_078[0x10];
			BodyComponentView* pAttachedBody;
			AnimationDataView* pData;
			void* pAttachedTo;
			std::byte pad_0A0[0x5'AC];
			Vector2View mShakeOffset;
		};

		static_assert(offsetof(AnimationView, mOffset) == 0x70);
		static_assert(offsetof(AnimationView, pAttachedBody) == 0x88);
		static_assert(offsetof(AnimationView, pData) == 0x90);
		static_assert(offsetof(AnimationView, pAttachedTo) == 0x98);
		static_assert(offsetof(AnimationView, mShakeOffset) == 0x6'4C);

		std::uint32_t hash_string(std::string_view value)
		{
			return g_string_intern(value.data(), value.size());
		}

		const char* get_string_property(SgdContextView* context, std::int32_t object, const char* property)
		{
			const auto value = g_nfcd_object_lookup(context->data, object, property);
			return value != 0 ? g_nfcd_to_string(context->data, value) : nullptr;
		}

		void hook_SGD_DeserializeAnimationData(SgdContextView* context, std::int32_t object, void* animation_data, void* animation_table)
		{
			const auto* name = get_string_property(context, object, "Name");
			if (name != nullptr)
			{
				AnimationFrameDataBinding binding{
				    .parent_id     = 0,
				    .override_type = FrameDataOverride::Inherit,
				};

				if (const auto* inherit_from = get_string_property(context, object, "InheritFrom"))
				{
					binding.parent_id = hash_string(inherit_from);
				}

				if (const auto* frame_data_file = get_string_property(context, object, "FrameDataFile"))
				{
					const auto normalized_path = big::string::to_lower(frame_data_file);
					if (normalized_path == "null")
					{
						binding.override_type = FrameDataOverride::Clear;
					}
					else
					{
						binding.override_type = FrameDataOverride::File;
						binding.file_name     = std::filesystem::path(normalized_path).filename().string();
					}
				}

				g_animation_frame_data[hash_string(name)] = std::move(binding);
			}

			big::g_hooking->get_original<hook_SGD_DeserializeAnimationData>()(
			    context,
			    object,
			    animation_data,
			    animation_table);
		}

		void patch_vtable_entry(void** entry, void* replacement)
		{
			DWORD old_protection;
			VirtualProtect(entry, sizeof(void*), PAGE_EXECUTE_READWRITE, &old_protection);
			*entry = replacement;
			VirtualProtect(entry, sizeof(void*), old_protection, &old_protection);
		}

		bool parse_frame_data_file(const std::filesystem::path& path, FrameDataSet& data_set)
		{
			std::ifstream file(path, std::ios::binary | std::ios::ate);
			if (!file)
			{
				return false;
			}

			const auto file_size = file.tellg();
			if (file_size < 0)
			{
				return false;
			}

			std::vector<std::byte> bytes(static_cast<std::size_t>(file_size));
			file.seekg(0, std::ios::beg);
			if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(file_size)))
			{
				return false;
			}

			BinaryReader reader(bytes);
			std::array<char, 4> magic{};
			std::uint32_t marker_count = 0;
			if (!reader.read(magic) || magic != std::array{'S', 'G', 'B', '1'} || !reader.read(marker_count))
			{
				return false;
			}

			for (std::uint32_t marker_index = 0; marker_index < marker_count; ++marker_index)
			{
				std::uint32_t name_length = 0;
				std::string marker_name;
				MarkerTrack marker{};
				std::int32_t end_frame = 0;
				std::uint32_t point_count = 0;

				if (!reader.read(name_length) || !reader.read_string(name_length, marker_name) || !reader.read(marker.begin_frame)
				    || !reader.read(end_frame) || !reader.read(marker.render_width) || !reader.read(marker.render_height)
				    || !reader.read(point_count) || !reader.read(marker.points, point_count))
				{
					return false;
				}

				data_set.insert_or_assign(hash_string(marker_name), std::move(marker));
			}

			return true;
		}

		void load_frame_data_files()
		{
			std::unordered_set<std::string> discovered_files;
			std::unordered_map<std::string, FrameDataSet> parsed_files;
			const auto plugins_data = g_file_manager.get_project_folder("plugins_data").get_path();
			for (const auto& entry : std::filesystem::recursive_directory_iterator(plugins_data, std::filesystem::directory_options::skip_permission_denied | std::filesystem::directory_options::follow_directory_symlink))
			{
				if (!entry.is_regular_file() || entry.path().extension() != ".sga")
				{
					continue;
				}

				const auto file_name = big::string::to_lower(entry.path().filename().string());
				if (!discovered_files.insert(file_name).second)
				{
					continue;
				}

				FrameDataSet data_set;
				if (!parse_frame_data_file(entry.path(), data_set))
				{
					LOG(ERROR) << "Could not load Bink frame data file: " << entry.path().string();
					continue;
				}

				parsed_files.emplace(file_name, std::move(data_set));
			}

			g_frame_data_sets = std::move(parsed_files);
			LOG(INFO) << "Loaded " << g_frame_data_sets.size() << " Bink frame data files";
		}

		const FrameDataSet* resolve_frame_data_set(std::uint32_t animation_id)
		{
			while (animation_id != 0)
			{
				const auto binding = g_animation_frame_data.find(animation_id);
				if (binding == g_animation_frame_data.end())
				{
					return nullptr;
				}

				switch (binding->second.override_type)
				{
				case FrameDataOverride::File:
				{
					const auto data_set = g_frame_data_sets.find(binding->second.file_name);
					return data_set != g_frame_data_sets.end() ? &data_set->second : nullptr;
				}
				case FrameDataOverride::Clear:   return nullptr;
				case FrameDataOverride::Inherit: animation_id = binding->second.parent_id; break;
				}
			}

			return nullptr;
		}

		const MarkerTrack* find_marker(std::uint32_t animation_id, std::uint32_t marker_id)
		{
			const auto* data_set = resolve_frame_data_set(animation_id);
			if (data_set == nullptr)
			{
				return nullptr;
			}

			const auto marker = data_set->find(marker_id);
			return marker != data_set->end() ? &marker->second : nullptr;
		}

		bool try_get_marker_frame_data(AnimationView* animation, std::uint32_t marker_id, MarkerFrameData& frame_data)
		{
			const auto* marker = find_marker(animation->pData->mName, marker_id);
			if (marker == nullptr)
			{
				return false;
			}

			frame_data = {
			    .point         = {},
			    .render_width  = marker->render_width,
			    .render_height = marker->render_height,
			};
			const auto point_index = static_cast<std::int64_t>(g_get_file_num(animation)) - marker->begin_frame;
			if (point_index >= 0 && static_cast<std::size_t>(point_index) < marker->points.size())
			{
				frame_data.point = marker->points[static_cast<std::size_t>(point_index)];
			}

			return true;
		}

		Vector2View* hook_get_marker_offset(AnimationView* animation, Vector2View* output, std::uint32_t marker_id)
		{
			MarkerFrameData frame_data{};
			if (!try_get_marker_frame_data(animation, marker_id, frame_data))
			{
				return g_original_marker_offset(animation, output, marker_id);
			}

			const auto get_draw_scale = reinterpret_cast<GetDrawScaleFn*>(animation->pVtable[kDrawScaleVtableSlot]);
			const float scale         = get_draw_scale(animation);
			const float body_scale    = animation->pAttachedBody->mScale;
			output->x = frame_data.render_width * 0.5f * scale * frame_data.point.x + body_scale * animation->mOffset.x;
			output->y = frame_data.render_height * -0.5f * scale * frame_data.point.y + body_scale * animation->mOffset.y;
			return output;
		}

		bool hook_check_marker_exists(AnimationView* animation, std::uint32_t marker_id)
		{
			return find_marker(animation->pData->mName, marker_id) != nullptr
			    || g_original_marker_exists(animation, marker_id);
		}

		Vector2View* hook_get_marker_location(AnimationView* animation, Vector2View* output, std::uint32_t marker_id)
		{
			MarkerFrameData frame_data{};
			if (!try_get_marker_frame_data(animation, marker_id, frame_data))
			{
				return g_original_marker_location(animation, output, marker_id);
			}

			Vector2View base_location{};
			g_original_marker_location(animation, &base_location, marker_id);

			const float angle     = g_get_draw_angle(animation);
			const float cosine    = std::cos(angle);
			const float sine      = std::sin(angle);
			const float rotated_x = cosine * frame_data.point.x - sine * frame_data.point.y;
			const float rotated_y = cosine * frame_data.point.y + sine * frame_data.point.x;

			const auto get_draw_scale = reinterpret_cast<GetDrawScaleFn*>(animation->pVtable[kDrawScaleVtableSlot]);
			const float scale         = get_draw_scale(animation);
			const float body_scale    = animation->pAttachedBody->mScale;

			output->x =
			    frame_data.render_width * 0.5f * scale * rotated_x + body_scale * animation->mOffset.x + base_location.x;
			output->y =
			    frame_data.render_height * -0.5f * scale * rotated_y + body_scale * animation->mOffset.y + base_location.y;

			if (animation->pAttachedTo != nullptr)
			{
				output->y -= g_get_z_location(animation->pAttachedTo) * kIsometricZRatio;
			}

			output->x += animation->mShakeOffset.x;
			output->y += animation->mShakeOffset.y;
			return output;
		}

		void install_marker_vtable_hooks()
		{
			const auto book_vtable_symbol     = big::hades2_symbol_to_address["??_7BookAnimation@sgg@@6B@"];
			const auto slide_vtable_symbol    = big::hades2_symbol_to_address["??_7SlideAnimation@sgg@@6B@"];
			const auto marker_offset_symbol   = big::hades2_symbol_to_address["sgg::BookAnimation::GetMarkerOffset"];
			const auto marker_exists_symbol   = big::hades2_symbol_to_address["sgg::Animation::CheckMarkerExists"];
			const auto marker_location_symbol = big::hades2_symbol_to_address["sgg::Animation::GetMarkerLocation"];
			if (!book_vtable_symbol || !slide_vtable_symbol || !marker_offset_symbol || !marker_exists_symbol || !marker_location_symbol)
			{
				LOG(WARNING) << "Bink marker hooks disabled because required marker symbols are unavailable";
				return;
			}

			auto** book_vtable  = book_vtable_symbol.as<void**>();
			auto** slide_vtable = slide_vtable_symbol.as<void**>();
			if (book_vtable[kMarkerOffsetVtableSlot] != slide_vtable[kMarkerOffsetVtableSlot]
			    || book_vtable[kMarkerExistsVtableSlot] != slide_vtable[kMarkerExistsVtableSlot]
			    || book_vtable[kMarkerLocationVtableSlot] != slide_vtable[kMarkerLocationVtableSlot]
			    || book_vtable[kMarkerOffsetVtableSlot] != marker_offset_symbol.as<void*>()
			    || book_vtable[kMarkerExistsVtableSlot] != marker_exists_symbol.as<void*>()
			    || book_vtable[kMarkerLocationVtableSlot] != marker_location_symbol.as<void*>())
			{
				LOG(WARNING) << "Bink marker hooks disabled because the marker vtable layout is unexpected";
				return;
			}

			g_original_marker_offset   = reinterpret_cast<MarkerVectorFn*>(book_vtable[kMarkerOffsetVtableSlot]);
			g_original_marker_exists   = reinterpret_cast<MarkerExistsFn*>(book_vtable[kMarkerExistsVtableSlot]);
			g_original_marker_location = reinterpret_cast<MarkerVectorFn*>(book_vtable[kMarkerLocationVtableSlot]);

			patch_vtable_entry(&book_vtable[kMarkerOffsetVtableSlot], reinterpret_cast<void*>(&hook_get_marker_offset));
			patch_vtable_entry(&book_vtable[kMarkerExistsVtableSlot], reinterpret_cast<void*>(&hook_check_marker_exists));
			patch_vtable_entry(&book_vtable[kMarkerLocationVtableSlot], reinterpret_cast<void*>(&hook_get_marker_location));
			patch_vtable_entry(&slide_vtable[kMarkerOffsetVtableSlot], reinterpret_cast<void*>(&hook_get_marker_offset));
			patch_vtable_entry(&slide_vtable[kMarkerExistsVtableSlot], reinterpret_cast<void*>(&hook_check_marker_exists));
			patch_vtable_entry(&slide_vtable[kMarkerLocationVtableSlot], reinterpret_cast<void*>(&hook_get_marker_location));

			LOG(INFO) << "Bink marker hooks installed for Book and Slide animations";
		}

	} // namespace

	void prepare_animation_data_load()
	{
		if (g_string_intern != nullptr)
		{
			load_frame_data_files();
		}
	}

	void init_hooks()
	{
		const auto string_intern             = big::hades2_symbol_to_address["sgg::HashGuid::StringIntern"];
		const auto deserialize_animation_data = big::hades2_symbol_to_address["sgg::SGD_DeserializeAnimationData"];
		const auto nfcd_object_lookup        = big::hades2_symbol_to_address["nfcd_object_lookup"];
		const auto nfcd_to_string            = big::hades2_symbol_to_address["nfcd_to_string"];
		const auto get_file_num              = big::hades2_symbol_to_address["sgg::BookAnimation::GetFileNum"];
		const auto get_draw_angle            = big::hades2_symbol_to_address["sgg::Animation::GetDrawAngle"];
		const auto get_z_location            = big::hades2_symbol_to_address["sgg::Thing::GetZLocation"];
		if (!string_intern || !deserialize_animation_data || !nfcd_object_lookup || !nfcd_to_string || !get_file_num
		    || !get_draw_angle || !get_z_location)
		{
			LOG(WARNING) << "Bink marker hooks disabled because required animation symbols are unavailable";
			return;
		}

		g_string_intern      = *string_intern.as_func<StringInternFn>();
		g_nfcd_object_lookup = *nfcd_object_lookup.as_func<NfcdObjectLookupFn>();
		g_nfcd_to_string     = *nfcd_to_string.as_func<NfcdToStringFn>();
		g_get_file_num       = *get_file_num.as_func<GetFileNumFn>();
		g_get_draw_angle     = *get_draw_angle.as_func<GetDrawAngleFn>();
		g_get_z_location     = *get_z_location.as_func<GetZLocationFn>();
		hooking::detour_hook_helper::add<hook_SGD_DeserializeAnimationData>(
		    "Capture Bink frame data associations",
		    deserialize_animation_data);
		install_marker_vtable_hooks();
	}
} // namespace big::hades::bink_markers
