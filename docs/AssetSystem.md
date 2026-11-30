# Asset system

> **Draft.** Not approved yet. Covers how assets are identified, stored on disk, imported, cooked, loaded and packed.

## The problem

What's in `Candle/src/Candle/Asset` today is a placeholder:

- An asset's ID is `std::hash(name + type)` (`AssetManager::HashToUUID`). Renaming an asset changes its ID and breaks
  everything that references it. Two assets of the same type can't share a name: `LoadAsset` unloads whichever one was
  there first. And `std::hash` isn't guaranteed to give the same value across standard library versions, so an ID can't
  safely be written to disk.
- There is no on-disk asset format. `MeshAsset` is built in code, and `Texture` points straight at a `.jpg` that gets
  decoded every run.
- `IAssetHandler::OnLoad` reads the file, decodes it and uploads it to the GPU in one call, synchronously, on the main
  thread. `GPUUploader` submits on the graphics queue and blocks in `WaitForLastUpload`.
- `ExtractToFramePacket` looks up every entity's mesh and texture in a hash map each frame, copying a `SharedPtr` each
  time, and dereferences the mesh without checking it.

## Goals

- IDs that survive renames and moves, both of the asset and of its source file.
- One runtime load path, cooked binary, shared by the editor and Dist builds.
- Import from common source formats, with import settings saved for each asset.
- Loading that doesn't stall the main thread or the graphics queue.
- A registry that can be queried and shown in a debug panel.
- Dist builds packed into a handful of files.

## Non-goals

- A database server, or our own check-out and locking. Git is the source of truth and the history. If binary assets
  ever need locks, `git lfs lock` does that.
- Open-world streaming with priorities and memory budgets. The state machine leaves room for it, but it isn't designed
  here.
- Importing proprietary formats directly (Affinity). Export to PNG or PSD instead.
- Hot reload in the first phases. The cook key makes it possible later: when a key changes, the asset reloads.

## How other engines do it

| | Source of truth | The "database" | Identity | Rename |
|---|---|---|---|---|
| UE5 | `.uasset` packages in Perforce; source path and hash kept for reimport | Asset Registry (scanned from package headers, cached to `AssetRegistry.bin`) plus the Derived Data Cache | Package path. `FPackageId` at runtime is a hash of it. | Redirector left at the old path |
| Unity | Source files with `.meta` sidecars | `Library/` import cache, artifact DB keyed by a hash of the inputs | 128-bit random GUID in the `.meta` | Free if the `.meta` moves with the file |
| Godot 4 | Source files with `.import` sidecars; `.tres`/`.tscn` text | `.godot/` imported cache plus `uid_cache.bin` | `res://` path, plus 64-bit random UID since 4.0 | UID survives it |
| Frostbite | Schema-defined (DDF) data; storage schema converted to a separate runtime schema | Data build into bundles and content-addressed storage | GUIDs | Safe |
| Naughty Dog | XML and text definitions in source control (moved there from MySQL after Uncharted 1) | The files themselves | Hashed string IDs | Text refactor |

What they agree on:

1. None of them uses a database server as the source of truth. Naughty Dog tried one and went back to files.
2. The "database" is really two derived things that can always be rebuilt: an index of what exists, and a cache of
   cooked data keyed by a hash of its inputs.
3. Identity is either a random ID (Unity, Godot 4, Frostbite) or a path that relies on fixups (UE's redirectors, or Naughty
   Dog's and Bitsquid's text refactors). An editor that renames things and scenes that reference assets both favour
   random IDs.

## The pieces

| Type | What it is |
|---|---|
| `AssetID` | A random 64-bit number, generated once when an asset is created or imported. 0 is invalid. Carries no type. |
| `AssetHandle<T>` | An `AssetID` with the asset type attached at compile time. What components and other assets hold. |
| Asset file | An engine-owned text file (`Crate.ctex`, `Crate.cmesh`, `Brick.cmat`) in git. It has an `Asset` header (ID, type, format version), a `Source` block for imported assets, and one `Properties` block that belongs to the asset's type. |
| `AssetFile` | The parsed asset file: a typed `AssetFileHeader` and `AssetSourceInfo`, which `AssetManager` reads itself, plus the type's `AssetProperties`, which only the type's own code understands. |
| `AssetRegistry` | Index of every asset file: ID → type, paths, hashes, dependencies. Can always be rebuilt from the asset files. |
| `AssetProperties` | Base struct for each type's `Properties` block (`TextureProperties`, `MaterialProperties`). Generic code holds it through `ScopedPtr<AssetProperties>`, and only the type's own code knows the fields. Each asset type names its struct with `using Properties`. |
| `IAssetImporter` | One per source format (`StbImporter` for png and jpg, `KtxImporter`, `GltfImporter` for glTF and blend). Not in Dist. Says which assets a source file holds, and on a cook decodes one of them and hands it to its type's cooker. Never writes files. |
| Cookers | One per asset type (`TextureCooker`, `MeshCooker`). Not in Dist. A plain class with a static `Cook` that takes the type's decoded struct (`DecodedTexture`) and properties, and returns the cooked binary. Importers call them directly; nothing registers them. |
| `IAssetLoader` | One per `AssetType`. Turns cooked bytes into a runtime object plus a GPU upload request. |
| `IAssetSource` | Gives back cooked bytes for an ID: the loose cook cache in development, a `.pak` in Dist. |
| `AssetManager` | The one entry point, like `RenderManager`, and the owner of everything else in this table. Loads and releases in every config; imports and cooks outside Dist. |

## AssetManager

`AssetManager` is the only asset type game code talks to, in the same way `RenderManager` is the only render type
`Application` sees. It owns the registry, the importers, the registered asset types, the `IAssetSource` and the load state
of every asset. Those stay separate classes behind it, so the registry's scanning or the cook key can be tested on its
own.

It does three things, and keeps them apart because they happen at different times:

| | When | What happens | In Dist |
|---|---|---|---|
| Import | Once per source file, from tools | The importer says which assets the source holds. `AssetManager` creates their IDs, writes their asset files and adds them to the registry. | No |
| Cook | Whenever a cook key is out of date | The source's importer decodes the asset and hands it to its type's cooker, and `AssetManager` writes `Cache/Cooked/<id>.bin`. | No |
| Load | Every run | `IAssetSource` gives back the cooked bytes, and the type's loader turns them into the runtime object. | Yes |

Cooking never writes the asset file. Cooking happens over and over (when settings change, an importer or cooker version is
bumped, or `Cache/` is deleted), and the asset file holds the ID. Rewriting it on every cook would put at risk the one thing
that must never change.

```cpp
// Threading: main thread only; reading and parsing run on job workers inside it
class AssetManager
{
public:
	template<IsAsset T> AssetHandle<T> Load(AssetHandle<T> handle);					// Acquires; returns at once
	template<IsAsset T> AssetHandle<T> Load(const std::filesystem::path& assetPath);	// The asset file's path, never the source's
	template<IsAsset T> const T* Get(AssetHandle<T> handle) const;						// nullptr until Ready
	template<IsAsset T> void Release(AssetHandle<T> handle);
	AssetState GetState(AssetID id) const;
	void Update();	// Once a frame: drains load results and checks transfer timelines

	// Also records how to create T::Properties, and the version of the type's cooker for the cook key
	template<IsCookableAsset T> void RegisterAssetType(ScopedPtr<IAssetLoader> loader, uint32_t cookerVersion);

#if !defined(CDL_DIST)
	std::expected<std::vector<AssetID>, ImportError> Import(const std::filesystem::path& source, const std::filesystem::path& destFolder);
	std::expected<void, ImportError> Reimport(AssetID id);
	std::vector<AssetID> FindBySource(const std::filesystem::path& source) const;
	std::expected<std::vector<AssetID>, ImportError> FindOrImport(const std::filesystem::path& source, const std::filesystem::path& destFolder);

	void RegisterImporter(ScopedPtr<IAssetImporter> importer);
#endif
};
```

- **`Load` never imports**, for four reasons:
  - Dist has no source files or importers, so an importing `Load` would do something different there. Unity's
    `AssetDatabase.LoadAssetAtPath` is the cautionary tale: it works in the editor and breaks in builds.
  - Importing has side effects: it writes files and creates IDs.
  - One source can hold several assets, so `Load<MeshAsset>("crate.gltf")` wouldn't say which mesh.
  - `Load` is meant to return at once, and an import plus cook can take seconds.
- **A path is only a key.** Loading by asset file path maps one path to exactly one asset, resolved through the
  registry. In Dist, the pak's table of contents carries the path → ID table, so the same call works there too. Godot's
  `load("res://icon.png")` works in exported games for the same reason: the path is remapped to data imported ahead of
  time.
- **`Load` acquires and `Release` releases.** See [Lifetime](#lifetime).
- **`FindOrImport`** is for dropping a file into Sandbox and using it straight away. It returns the existing IDs if the
  source was imported before, and imports it otherwise. The caller then passes one of the IDs to `Load`, so the code
  still shows both steps.
- **One class, not an editor manager and a runtime manager behind an interface.** The load path is the same in both.
  The only differences are where cooked bytes come from, which `IAssetSource` already covers, and whether importers are
  registered.
- **Each module registers its own types.** `RenderManager` registers the mesh and texture asset types with their
  loaders and cooker versions (`RegisterAssetType<Texture>(..., TextureCooker::kVersion)`), and the importers for their
  formats outside Dist, as `RegisterAssetHandlers` does today, so the Asset module never includes Render.

## Asset identity

### AssetID

```cpp
using AssetID = uint64_t;
inline constexpr AssetID kInvalidAssetID = 0;
```

Generated once, from a 64-bit random source (`Platform::` over `BCryptGenRandom`, or an `mt19937_64` seeded once),
and never changed. With 100k assets, the chance of any collision is about 3 in 10 billion. The registry checks for
duplicates anyway (see [Renames, moves and copies](#renames-moves-and-copies)).

The ID doesn't encode the type. The registry stores the type, and `AssetHandle<T>` gives the compile-time check:

```cpp
template<IsAsset T>
struct AssetHandle
{
	AssetID ID{ kInvalidAssetID };
};
```

Resolving a handle asserts that the type in the registry matches `T::kType`. That replaces the "AssetID collision"
asserts in today's `AssetManager.h`.

### Built-in and transient assets

- **Built-in** assets are made in code and referenced from data, such as the error texture. They get fixed, well-known
  IDs, listed together in one header.
- **Transient** assets are made at runtime and never saved, such as Sandbox's `TestMesh`. They get a freshly generated
  ID and a registry entry marked transient, with no asset file.

`HashStringToUUID` stays for things that really are looked up by name (string IDs, console commands). It stops being
used for asset identity.

### The asset file

Every asset, imported or authored, has one engine-owned text file, and the ID lives in its header. There is no `.meta`
sidecar: a sidecar is only needed when the engine can't write into the file it describes. Here the engine writes the
asset file itself, and the source file stays untouched. Tools like Blender overwrite their own files on save, and
changing the source would also change its hash.

An imported texture:

```yaml
Asset:
  ID: 0x8F3A2C9174D2B6E1
  Type: Texture
  FormatVersion: 1
Source:
  Path: ../Source/Textures/crate.png    # Relative to this file
  SubPath: ""
  Hash: 0x51C0FFEE...                   # Of the source bytes
Properties:
  Usage: Color
  ColorSpace: Srgb
  GenerateMips: true
  Compression: None
```

An authored material. Its contents are the source, so it has no `Source` block, and its `Properties` are the content:

```yaml
Asset:
  ID: 0x2D44E0A1B3C79F05
  Type: Material
  FormatVersion: 1
Properties:
  BaseColor: { ID: 0x8F3A2C9174D2B6E1, Hint: Textures/Crate, Sampler: LinearWrap }
  Roughness: 0.8
```

Every asset file has the same three blocks, whatever its type:

```cpp
struct AssetFileHeader
{
	AssetID ID{ kInvalidAssetID };
	AssetType Type;
	uint32_t FormatVersion{ 0 };
};

struct AssetSourceInfo
{
	std::filesystem::path Path;
	std::string SubPath;
	uint64_t Hash{ 0 };
};

struct AssetFile
{
	AssetFileHeader Header;
	std::optional<AssetSourceInfo> Source;	// Imported assets only
	ScopedPtr<AssetProperties> Properties;
};
```

- **Typed for what the engine needs to understand, opaque for what only the asset's type understands.** The registry
  scan needs the ID and type. Relinking and the cook key need the source path and hash. So those are plain structs that
  `AssetManager` parses itself. If the ID lived inside the opaque block, the registry couldn't scan without code for
  each type.
- **Reading `Properties` needs the type to be registered** (see [Typed properties](#typed-properties)), since
  registering a type records how to create its properties struct. The registry scan reads only the header and the
  source block, and leaves `Properties` empty.
- **One `Properties` block per type**, rather than an `Import` block for imported types and a body (`Material:`) for
  authored ones. Generic code finds the type's block without knowing the type, and the cook key becomes one formula
  for every type (see [Cook key](#cook-key)). A type with both import settings and authored data, such as a mesh with
  default material slots, just keeps both in its struct.
- **The key isn't `Data`**, because `TextureData` and `MeshData` already name the runtime structs.
- References are always IDs. The serializer also writes a `Hint` with the target's path when it saves. Godot does the
  same: it makes diffs readable, and lets someone relink a reference by hand if an ID is ever lost. The ID wins whenever
  both are present.
- Asset files hold properties only: settings and authored content. Cooked data never goes in them, and nor does bulk
  data like vertex arrays.
- `FormatVersion` covers the layout of the asset file itself. Loaders upgrade older versions when they read them, and
  the editor writes the new version the next time it saves.

### One source, many assets

Importing a glTF writes one asset file for each mesh, material and embedded image it contains. Each file points at the
same source, and its `SubPath` says which part. That makes each of them its own asset that can be referenced on its own.

`Source.Path` says which file on disk the asset came from. `SubPath` says which part of that file it is:

| Asset | `Source.Path` (relative to the asset file) | `SubPath` |
|---|---|---|
| `Crate.ctex` from a png | `../Source/Textures/crate.png` | `""` |
| `Crate.cmesh` from a glTF | `../Source/Models/crate.gltf` | `meshes/Crate` |
| `Rust.cmat` from the same glTF | `../Source/Models/crate.gltf` | `materials/Rust` |
| A texture embedded in a `.glb` | `../Source/Models/crate.glb` | `images/0` |
| A mesh from a `.blend` | `../Source/Models/crate.blend` | `meshes/Crate`, since it goes through the glTF exporter |

- **`Source.Path` is a `std::filesystem::path`**, because it really is a file location. It's written in the generic
  form (`generic_string()`), so it always uses `/` and diffs the same on every machine.
- **`SubPath` is a `std::string`, not a `path`.** It never touches the disk. It's a key the importer makes up to point
  inside its own format, and `AssetManager` only ever compares it for equality. A `path` would bring the wrong rules:
  - On Windows it treats `\` and `/` as the same and prefers `\`, so `meshes/Crate` could be written back as
    `meshes\Crate` and stop matching.
  - It reads Blender's `Crate.001` as having an extension, splits a mesh named `Body/Upper` into two components, and
    treats `..` as "up a directory".
  - It stores `wchar_t` on Windows, so non-ASCII names can fail to round-trip through a `std::string`.
  - Other importers have their own shapes (`layers/Background` for a PSD, `clips/Run` for animations). The `/` is
    only a convention for readability.
- **How stable the `SubPath` is decides whether a re-import keeps IDs.** For glTF, the `SubPath` is the name when it's
  present and unique within its kind (`meshes/Crate`), and the index otherwise (`meshes/#3`). Names survive reordering
  in Blender but not renaming; indices survive renaming but not reordering. Either way, renaming a mesh in the modelling
  tool is the case that breaks references. Unity builds its sub-asset IDs from object names and has the same well-known
  problem.
- **External images are their own sources.** When a glTF names an image by file (`crate_albedo.png`), the png is
  imported as an ordinary texture with an empty `SubPath`, not as `images/0` of the glTF. Two models sharing that png
  then share one texture asset, and editing the png only recooks the texture. Only images embedded in a `.glb` or a
  data URI get a `SubPath` into the model. `GltfImporter` still sets the texture's usage from the material slot when
  it first creates the png's asset file.

**Re-importing matches existing asset files by `SubPath` and keeps their IDs.** Without that, every re-import would
mint new IDs and break every reference. Unity's `fileID` and UE's reimport both exist to solve exactly this. A sub-asset
that has disappeared from the source keeps its asset file, flagged as missing its source, until someone deletes it.

**Re-importing never rewrites an existing asset file's `Properties`.** It only updates `Source.Hash`, and writes new
asset files for sub-assets that weren't there before. The user's edits survive, and keys added in a later version come
in through `Read`'s defaults without the file being rewritten.

### Renames, moves and copies

| What happened | Result |
|---|---|
| Asset file renamed or moved in the editor | Nothing breaks. The ID is unchanged, and the registry updates the path. |
| Asset file renamed or moved in Explorer | Nothing breaks. The next scan finds the same ID at the new path. |
| Source file moved or renamed | `Source.Path` now points nowhere, and the registry flags the asset. Its cooked data still loads, because the cache is keyed by ID. A relink fixes the path. |
| Asset file copied in Explorer | Two files with one ID. The scan keeps the ID on the file it already knew about, gives the copy a new ID, rewrites the copy and warns (Unity does the same). |
| Asset file deleted | References to it resolve to the fallback, and the registry can list them as broken. |

## Data tiers and on-disk layout

| Tier | What | Format | In git |
|---|---|---|---|
| Source | png, jpg, ktx, gltf/glb, blend | Whatever the tool writes | Yes (LFS for binaries) |
| Asset files | Header, source link and `Properties`: settings for imported assets, the contents of authored ones (material, scene, prefab) | Text | Yes |
| Cooked | What loaders read | Binary, one format per type | No, rebuildable |

```
<Root>/
  Assets/                  asset files, and source files next to them or under Source/
  Cache/                   safe to delete at any time
    Registry.bin
    Cooked/<AssetID>.bin   plus the cook key it was built from
```

There are two roots: the engine's (today's `EngineAssetDir`) and the project's. Each has its own registry scan, and
built-in IDs only ever appear in the engine's root.

### Cooked formats

- **Texture: KTX2.** It's the standard container, and the KTX library is already in `vendor`. The first phase cooks
  RGBA8 with mips. Adding BCn compression means adding block formats to `TextureFormat` (only `Rgba8`, `Rg8` and `R8`
  today) and to `TexturePool`, and choosing a BC7 encoder. Importing a `.ktx` source is close to copying it straight
  through.
- **Mesh: a custom binary.** A header (magic, version, vertex layout, counts, bounds, a submesh table), then the vertex
  and index data, aligned so they can be copied straight into staging memory. Optimizing vertex order with
  meshoptimizer at cook time is an easy win later.
- **No AssetID inside cooked bytes.** The loader is given the ID, and cooked data is found by ID (`Cache/Cooked/<id>.bin`,
  or the pak's table of contents). Putting the ID in the bytes too would mean two assets with the same source and
  settings no longer cook to identical bytes, and an asset file copied in Explorer (which gets a fresh ID) would need
  recooking for no reason. A small header (magic, type, cooker version) is enough for validation.
- **Authored types** (material, scene) cook too, so the runtime has only one load path. They have no importer, so
  `AssetManager` cooks them with `CookFromProperties`: to start with, the cooked form is a copy of their emitted
  `Properties`, and it only goes binary once parsing time is actually a problem.
- **Shaders stay out of this for now.** `Build.py shaders` already compiles Slang to SPIR-V, and nothing references a
  shader from data yet. Treat compiled SPIR-V as cooked assets once materials need to name their shaders.

## Registry

```cpp
struct AssetRegistryEntry
{
	AssetID ID;
	AssetType Type;
	std::filesystem::path AssetPath;
	std::filesystem::path SourcePath;
	std::string SubPath;
	uint64_t SourceHash;
	uint64_t CookKey;
	std::vector<AssetID> Dependencies;
	AssetEntryFlags Flags;      // A bitmask: Transient, BuiltIn, MissingSource, OutOfDate
};
```

- **Startup**: load `Registry.bin`, then check each asset file's last-modified time and size, re-parse only the headers
  that changed, and drop entries whose file is gone. With no cache, it does a full scan.
- **Dist**: there are no asset files. The `.pak` table of contents is the registry.
- **Queries**: by ID, by type, by path. Who depends on a given asset (reverse dependencies) is worked out when asked,
  not stored.
- **Threading**: built and changed on the main thread only. A load request records the cooked path and the loader it
  needs when it's made, so load jobs never touch the registry.
- **Debug panel**: a table filterable by type and name, showing each asset's state, reference count, cooked size, any
  missing-source or out-of-date flags, and its dependencies. The panel only shows what the registry knows; the logic
  behind it is tested in `Candle-Test`.
- **Console commands**: `asset.list [type]`, `asset.rescan`, `asset.import <source>`, `asset.cook <id|all>`,
  `asset.reload <id>`.

## Import and cook

```
Import (once, tools only):  source → importer for its extension: Discover → AssetManager writes asset files (new IDs) → registry
Cook   (repeatable):        asset file + source → importer for its extension: Cook → decoded data → the type's cooker → Cache/Cooked/<id>.bin
Load   (every run):         ID → IAssetSource → cooked bytes → loader → runtime object
```

There's one importer per source format and one cooker per asset type. The importer knows its format, the cooker knows
its type's cooked output, and the importer calls the cooker directly with concrete types:

| Source | Importer | Assets it holds | Cooked by |
|---|---|---|---|
| png, jpg | `StbImporter` | One texture | `TextureCooker` |
| ktx2 | `KtxImporter` | One texture | `TextureCooker` |
| gltf, glb, blend | `GltfImporter` | Meshes, materials, embedded images | `MeshCooker`, `CookFromProperties`, `TextureCooker` |
| None (authored) | None | A material, scene or prefab | `CookFromProperties` |

- **Importing and cooking both go to the importer for the source's extension.** A cook reads the asset file's
  `Source.Path`, finds the importer by its extension, and calls `Cook` with the `SubPath` and the properties. The
  importer decodes that one asset and hands it to its type's cooker: `GltfImporter` sends `images/0` to `TextureCooker`
  and `meshes/Crate` to `MeshCooker`.
- **Cookers aren't registered and have no interface.** Each is a plain class with a static `Cook` that takes concrete
  types, and importers call it directly. `AssetManager` never holds decoded data, so decoded data needs no base class
  and nothing gets cast on the way from importer to cooker.
- **Format knowledge and type knowledge each live in one place.** Only `GltfImporter` parses glTF, and only
  `TextureCooker` writes KTX2, whichever format the pixels came from. An image embedded in a `.glb` is decoded with the
  same small stb helper `StbImporter` uses, so `GltfImporter` depends on that helper and on the cookers, never on another
  importer.
- **Materials cook from their properties alone.** Re-importing never rewrites `Properties`, so a glTF material's
  properties are fixed when it's first imported. `CookFromProperties` emits the `Write` output as the cooked bytes, and
  it's the one material cook: `GltfImporter` calls it for `materials/...`, and `AssetManager` calls it for asset files
  with no `Source`. A glTF material keeps its `Source` block only so a re-import can match it and keep its ID.

**A cook must be repeatable from the asset file plus the source alone.** `Cache/` can be deleted at any time, and
bumping an importer or cooker version recooks what it affects, so nothing from the moment of import can be required
later. Three things follow from that:

- **`Cook` can't use what `Discover` produced.** It reads the source again, on every cook.
- **Cooking never writes the asset file.** Cooks happen on demand inside a `Load`, and asset files are in git. A load
  that rewrites tracked files is exactly the side effect `Load` must not have.
- **What an importer works out is either stored or re-read.** Anything the source can't tell you (usage, color space)
  is stored in `Properties`. Anything it can tell you (size, format, the pixels themselves) is read from the source
  again on each cook and never goes in the asset file. The source hash says when it has changed.

For a texture, each piece of data has one owner:

| Data | Worked out by | When | Lives in |
|---|---|---|---|
| Usage, color space, mips, compression | `Discover` guesses, then the user edits | Once, at import | The asset file's `Properties` |
| Size, format, pixels | The importer decodes them | Every cook | `DecodedTexture`, in memory only, on its way to `TextureCooker` |
| Cooked format (R8, RG8, RGBA8, later BCn) | `TextureCooker`, from the decoded format and the usage | Every cook | The cooked KTX2 header |

```cpp
struct SourceFile
{
	std::filesystem::path Path;
	std::span<const std::byte> Bytes;
};

struct ImportedAssetDesc
{
	AssetType Type;
	std::string SubPath;
	ScopedPtr<AssetProperties> DefaultProperties;
};

class IAssetImporter
{
public:
	virtual ~IAssetImporter() = default;
	virtual std::span<const std::string_view> GetSupportedExtensions() const = 0;
	virtual uint32_t GetVersion() const = 0;		// Bump when decoding changes; each cooker versions its own output

	// Every asset the source holds, each with default properties guessed from the file. Reads headers and structure only.
	virtual std::expected<std::vector<ImportedAssetDesc>, ImportError> Discover(const SourceFile& source) = 0;

	// Decodes one asset and hands it to its type's cooker. Properties only go in.
	virtual std::expected<std::vector<std::byte>, ImportError> Cook(const SourceFile& source, std::string_view subPath, const AssetProperties& properties) = 0;
};

// Render/Assets/TextureCooker.h
struct DecodedTexture
{
	TextureFormat Format{ TextureFormat::Undefined };
	glm::uvec2 Extent{ 0 };
	std::vector<std::vector<std::byte>> Mips;
};

class TextureCooker
{
public:
	static constexpr uint32_t kVersion = 1u;
	static std::expected<std::vector<std::byte>, ImportError> Cook(const DecodedTexture& decoded, const TextureProperties& properties);
};

// Inside GltfImporter::Cook, roughly
if (subPath.starts_with("images/"))
	return TextureCooker::Cook(decodedImage, *textureProperties);
if (subPath.starts_with("meshes/"))
	return MeshCooker::Cook(decodedMesh, *meshProperties);
if (subPath.starts_with("materials/"))
	return CookFromProperties(properties);
```

- **Importers never touch the disk.** `AssetManager` reads the source once (it needs the bytes to hash them anyway) and
  passes them in, so importers can be unit-tested on in-memory data. The path is still passed, because `GltfImporter`
  has to resolve a glTF's external `.bin` and image files, and runs Blender for a `.blend`.
- **Cookers can be tested without any source file.** Build a `DecodedTexture` by hand and check the format choice and
  the mips directly.
- **Importers never create IDs or write files.** `AssetManager::Import` does both, in one place for every format. It
  reuses the ID of any existing asset file with the same `SubPath`, creates new IDs for the rest, and writes each asset
  file's header and `Source` block itself. The only part an importer contributes is `DefaultProperties`, which becomes
  the `Properties` block (see [Import settings](#import-settings)).
- **`Discover` guesses the properties once, and `Cook` only reads them.** After import, the asset file is their only
  owner. If cooking guessed again, a texture the user set to `NormalMap` would go back to `Color` because of its name.
  It also keeps cache hits cheap: the cook key comes from the asset file and the source hash before anything is
  decoded, so a hit skips `Cook` entirely.
- **`Discover` reads headers and structure only**: `stbi_info_from_memory` for a png, the JSON for a glTF, never the
  pixels or the buffers. Guessing defaults doesn't need them, and a header read is enough to reject a corrupt file at
  import instead of at its first cook.
- **What `AssetManager::Import` returns** is the asset file and source paths along with the IDs. That's the manager's
  result, not an importer's.
- **The properties cast is checked.** Cooks are routed by the source's extension, not by the asset file's `Type`, so a
  hand-edited asset file can hand `StbImporter` a mesh's properties. Importers `dynamic_cast` the properties to the
  struct the sub-path needs and return an `ImportError` when they don't match. RTTI is already on, for
  `DynamicPointerCast`.
- **`DecodedTexture` is the contract between the texture importers and `TextureCooker`.** It's a plain struct with no
  base class. It describes pixels the way KTX2 does (a format and a mip chain), so stb decodes to the narrowest format
  that holds the file's channels: R8, RG8 or RGBA8, with RGB widened to RGBA8. A KTX2 source passes its own format and
  mips through, and `TextureCooker` copies it nearly straight when it already matches the settings.
- **Cooking isn't serializing.** The asset file says how to cook, and the cooker does the work: for a texture that's
  picking R8, RG8 or RGBA8 by usage, generating mips, later block compression, then writing KTX2.
- **Importers and cookers live with the types they produce.** `StbImporter`, `GltfImporter`, `TextureCooker` and
  `MeshCooker` sit in `Render/Assets`, so the Asset module never includes Render. `CookFromProperties` is generic, so
  it sits in `Asset`.
- Importers to start with:
  - `StbImporter`: png and jpg (today's `TextureLoader`)
  - `KtxImporter`: ktx2 through libktx
  - `GltfImporter`: glTF through cgltf (one header, in the same spirit as stb; fastgltf is the faster alternative), and
    `.blend`
- **`.blend`**: `GltfImporter` runs Blender headless (`blender -b file.blend --python ExportGltf.py -- <out>`) into a
  temporary folder, then reads the result as a glTF. Each machine sets the Blender path in a local config file that
  isn't in git, and the Blender version goes into the cook key.

What this split costs:

- **Two versions in the cook key**, the importer's and the cooker's (see [Cook key](#cook-key)).
- **`DecodedTexture` is shared by every texture importer**, so changing it touches all of them. There are three, and
  the struct is small.
- **Each texture format is its own importer.** Adding exr or hdr means a new importer that decodes into a
  `DecodedTexture` and calls `TextureCooker`.

Compared with one importer per asset type (Unity's `TextureImporter`, Godot's `ResourceImporterTexture`): those keep
every texture format in one class, but then a model format that holds textures has to either teach the texture importer
to read the model's container, or extract the images into separate files at import, which is what Unity and Godot do.
An importer per format keeps the `.glb` whole and the glTF parsing in one place. UE's Interchange is the same split at
a much larger scale: translators per format and factories per asset type, with typed payloads between them.

### Import settings

`Import` takes no settings. The importer fills in defaults from what the source file can tell it, plus a few
conventions, and writes them into the asset file. If a guess is wrong, the user changes the setting afterwards. That
changes the cook key, so the asset recooks the next time it loads. Unity, UE and Godot all work this way.

Where a texture's settings come from:

| Setting | Where it comes from |
|---|---|
| Size, channel count, bit depth | The file. `stbi_info_from_memory` reads them without decoding. They aren't stored as settings, since the file decides them. |
| Format | Chosen by `TextureCooker` from the decoded format and the usage, so it isn't a setting either. |
| Usage (color, normal, mask) | Can't be read from a png. Guessed from the name: `_n` or `_normal` means normal, `_orm` or `_mask` means mask, anything else means color. |
| Color space | Follows from usage: color is sRGB, everything else is linear. A png's sRGB and gAMA chunks aren't trusted, because most tools write them on everything (normal maps included) and stb ignores them. |
| Generate mips | On by default. |

- **KTX2 sources** decide nearly everything themselves, since the header holds the Vulkan format and the transfer
  function. Their settings are almost empty.
- **Textures inside a glTF** get their usage from the material slot that uses them. The glTF spec says base color and
  emissive textures are sRGB, and the others are linear.
- **Godot's "Detect"**: Godot sets a texture's normal-map flag to "Detect" and reimports the texture the first time a
  material uses it as a normal map. That needs tracking from textures back to the materials that use them, so it's for
  later.
- **The sampler isn't an import setting.** It doesn't change the cooked bytes, so it's chosen where the texture is used:
  on the material slot, as in the material example above. Today `ExtractToFramePacket` hard-codes `LinearClamp`, and
  `TextureData::Sampler` is never read.

Changing settings:

- For now, edit the asset file's `Properties` block, then run `asset.reload` or `Reimport`. An inspector in the asset debug
  panel comes later.
- For batches, a project-level rules file maps a folder or name suffix to a preset. Importers check it when filling in
  defaults (Unity's Preset Manager works this way).
- `Import` has no settings argument. Overrides passed in code end up scattered across call sites, whereas rules files
  and asset files keep them in data.

### Typed properties

Each type's `Properties` block looks different:

```yaml
# Box.ctex
Properties:
  Usage: Color
  ColorSpace: Srgb
  GenerateMips: true
  Compression: None

# Crate.cmesh
Properties:
  Scale: 0.01
  GenerateTangents: true
  OptimizeVertexOrder: true
```

Each type reads its block into a plain struct of its own, while the parsed YAML tree is still alive. From then on
the struct is what gets passed around, behind a base class. This is the same pattern as `LoadedAsset` and today's `IAssetHandler` / `AssetHandler<T>`. Sketched here with rapidyaml; any library looks the same:

```cpp
// Asset/AssetProperties.h
struct AssetProperties
{
	virtual ~AssetProperties() = default;
	virtual void Read(ryml::ConstNodeRef node) = 0;		// Only the keys present overwrite the defaults
	virtual void Write(ryml::NodeRef node) const = 0;
};

// Render/Assets/TextureProperties.h
struct TextureProperties : AssetProperties
{
	TextureUsage Usage{ TextureUsage::Color };
	TextureColorSpace ColorSpace{ TextureColorSpace::Srgb };
	bool GenerateMips{ true };
	TextureCompression Compression{ TextureCompression::None };

	void Read(ryml::ConstNodeRef node) override;
	void Write(ryml::NodeRef node) const override;
};
```

`Read` fills in an object that already exists, rather than being a static factory that makes one. A virtual can't
create the object it's called on, so creating it is the job of the type's registration (below), and `Read` and `Write`
are a matching pair of virtuals on the base.

Each asset type names its properties struct the same way it names `kType`, and registering the type records how to
create one:

```cpp
class Texture : public Asset
{
public:
	inline static constexpr AssetType kType = AssetType::Texture;
	using Properties = TextureProperties;
	...
};

template<typename T>
concept IsCookableAsset = IsAsset<T>
	&& std::derived_from<typename T::Properties, AssetProperties>
	&& std::default_initializable<typename T::Properties>;

// AssetManager: records T::kType → the loader, the cooker's version and how to create a T::Properties
template<IsCookableAsset T>
void RegisterAssetType(ScopedPtr<IAssetLoader> loader, uint32_t cookerVersion);
```

- **Forgetting a piece is a compile error.** The concept catches an asset type without `Properties`, which is the
  enforcement the old `AssetManager.h` comment wanted for `kType`. A properties struct without `Read` or `Write` is
  abstract, so `ScopedPtr<T>::Create()` won't compile for it. `Texture.h` includes `TextureProperties.h`. Both live in
  `Render/Assets` and the struct has no dependencies, so that costs nothing, even in Dist.
- **Registration creates properties, not an importer.** Not every asset has a source (authored materials), and one
  importer's `Discover` can return several types (`GltfImporter` returns meshes, materials and images).
- **If the runtime `Texture` shouldn't know about properties**, a trait does the same job:
  `template<> struct AssetTraits<Texture> { using Properties = TextureProperties; };` in the cooker's header. The
  nested alias is simpler and matches `kType`.
- **Importers and cookers are typed by hand, with no template layer.** `StbImporter` knows it produces textures, so
  `Discover` returns `ScopedPtr<TextureProperties>::Create()` as its `DefaultProperties` (`ScopedPtr` already converts
  derived to base, `ScopedPtr.h:21`). `Cook` checks its one cast and passes `TextureCooker` the concrete struct (see
  [Import and cook](#import-and-cook)).
- **Member defaults are the engine's defaults.** The object starts with them and `Read` only assigns the keys it
  finds, so a missing key keeps its default without any code for it. Adding a property later doesn't break existing
  asset files, and an asset file with no `Properties` block at all (a KTX2 texture with nothing to set) gets a valid
  struct of defaults.
- **A value that won't parse** keeps its default, like a missing key, and logs a warning, which is why `Read` returns
  `void`. If a bad value should fail the cook instead, `Read` can return `std::expected<void, ...>` later without
  changing anything else.
- **Reloading and reverting**: an inspector can call `Read` again on the object it's already editing.
- **A material's struct (`MaterialProperties`) holds its content** instead of import settings. The machinery is the
  same.

How each step uses it:

| Step | What happens |
|---|---|
| Read an asset file | `AssetManager` parses the file and reads the header and `Source` itself. It creates the properties struct registered for the file's `Type`, then calls `properties->Read(...)` on the `Properties` node if the file has one. After that the tree can go. |
| Write an asset file | `AssetManager` writes the header and source, calls `properties->Write(tree["Properties"])` and emits the file. |
| Import | The importer returns `ImportedAssetDesc` with its typed defaults. `AssetManager` writes them out like any other properties. |
| Cook | `AssetManager` finds the importer for the source's extension and calls `Cook` with the `SubPath` and the properties. The importer checks its cast, decodes, and passes both to the type's cooker. An asset with no source goes to `CookFromProperties`. |
| Hash | Generic, in `AssetManager`: `Write` into a fresh tree, emit it and hash the text. `Write` always writes keys in the same order, so key order and comments in a hand-edited file don't change the cook key, and no type writes its own hash. |
| Inspect | For now, each type registers a `DrawProperties(T::Properties&)` when it registers. |

- **The library's nodes never outlive the call that parsed them.** Every node is used inside one `Read` or `Write`,
  while its tree is alive, so rapidyaml's non-owning `NodeRef` is fine and nothing like a tree of our own is needed. A
  small `YamlReader` holding a node reference, with a `ReadOr(key, default)` helper, keeps library calls out of each
  type's `Read`. It stores nothing and lives only for the call, so the ownership problem doesn't come back.
- **What this gives up**: keys that `Read` doesn't recognise (a typo, or a key from a newer version) are dropped the
  next time the file is rewritten. Files are only rewritten when an inspector saves, since re-importing doesn't touch
  `Properties`, so this rarely matters.
- **Reflection later**: the ECS will need reflection to serialize components anyway. Once that exists, these structs can
  be reflected, the hand-written `Read`/`Write` pairs go away and the inspector becomes generic. Don't build a separate
  property schema system before then. Scenes and components follow the same pattern until then: typed structs reading
  and writing against the library inside one call.

The other ways to carry properties whose type generic code doesn't know:

| Option | Why not |
|---|---|
| **A polymorphic `AssetProperties` base** (chosen) | It does need a factory to read an asset file, but registering the type provides one, alongside the loader `AssetManager` already keeps by type. |
| `void*`, cast in the importer | Nothing owns it, so nothing can delete it. `AssetManager` can't `Write` it, to save a file or compute the cook key, without knowing the type. A mesh's properties reaching the texture cooker would be misread silently. The base class keeps the same `static_cast` and adds a destructor, `Write` and a debug check. |
| `std::variant<TextureProperties, MaterialProperties, ...>` | Easiest to read, and `Overloaded` would keep `std::visit` tidy. But it's a closed set: Asset would have to depend on Render, which already depends on Asset, and every new type means editing one central list. |
| `DataNode<T>`, or templated interfaces such as `IAssetImporter<TProperties>` | Templates don't hide the type. `DataNode<TextureProperties>` and `DataNode<MaterialProperties>` are unrelated types, so one `ImportedAssetDesc` or one importer list can't hold either without a shared base. Adding that base gives the chosen design. |
| Candle's own value tree (a JSON-like `DataNode`) holding each block untyped | Works, and keeps unknown keys, but it's a recursive, variant-based tree to write and maintain for one reason: carrying properties around after the YAML tree is gone. Reading them into typed structs while the tree is alive removes that reason. |

Godot carries import settings untyped, as a dictionary of variants in each `.import` file's `[params]` section. Unity
and UE are typed all the way down (importer classes with serialized fields, `UPROPERTY`s), because they have
reflection to do the serializing. Candle sits between the two: typed structs, with hand-written `Read`/`Write` until
reflection arrives.

### Cook key

`CookKey = hash(SourceHash or 0, PropertiesHash, importer version, cooker version, Blender version where it applies)`, where
`PropertiesHash` is the hash of the emitted `Write` output (see [Typed properties](#typed-properties)). It uses a fixed
hash (XXH64 or FNV-1a), never `std::hash`.

- It's the same formula for every type. An authored type has no source, and its properties are its content, so editing
  a material recooks it without any special case.
- Only include what changes the cooked bytes. A material's cooked form names its textures by ID instead of embedding
  them, so editing a texture doesn't recook the materials that use it.
- Two versions go in, and either bump recooks what it affects the next time it's loaded:
  - The importer's `GetVersion`: bump it when its decoding changes. Only assets from that format recook.
  - The cooker's `kVersion`, recorded when the type is registered: bump it when its output changes. A `TextureCooker`
    change recooks every texture, whichever format it came from, without touching any importer.
- An asset with no source has no importer, so its importer version is 0.

### Cook on demand

When a load request finds no cooked file, or a stale one, it cooks first (on a job) and then loads. This is the only
tools-only step a `Load` can trigger. Cooking writes nothing but `Cache/`, never asset files or IDs, so the only visible
effect is a slower first load. In Dist a missing cooked file is an error and the asset resolves to its fallback. A
batch cook (`asset.cook all`, and later a `Build.py cook` step) is the same thing run over every asset in the registry.

## Runtime loading

```cpp
class IAssetLoader
{
public:
	virtual ~IAssetLoader() = default;
	virtual AssetType GetAssetType() const = 0;

	// Threading: called on a job worker; must not touch pools, the registry or other assets
	virtual std::expected<ScopedPtr<LoadedAsset>, LoadError> Load(AssetID id, std::span<const std::byte> cooked) = 0;
};
```

`LoadedAsset` holds the CPU-side object plus anything it needs uploaded (vertex and index data, the texture's mip
levels). It's a base struct with one derived struct per type, returned through a `ScopedPtr` so the derived data isn't
sliced off. The main thread then creates the pool slot and queues the upload, because
`GeometryPool` and `TexturePool` are main-thread-only.

### States

```
Unloaded → Queued → Loading → Uploading → Ready
                       └──────────┴──────→ Failed
```

- **Loading**: read and parse on a job worker, using `JobSystem::KickJob` and `Platform::ReadFile`. The result goes into
  an `MPSCRingBuffer`, which the main thread drains once a frame.
- **Uploading**: submitted on the transfer queue. The asset becomes **Ready** once
  `GetCompletedTimelineValue(Transfer)` reaches its upload's value. That's checked each frame and never waited on.
- **Unloaded while still loading**: the asset is marked so that, when its job finishes, its result is released instead
  of published.
- **Fallbacks**:
  - A texture that isn't Ready resolves to `DefaultTexture::Error`, which `TexturePool` already does for invalid
    handles. A separate "loading" texture can come later.
  - A mesh that isn't Ready isn't drawn.

### Lifetime

The `AssetManager` owns asset objects and keeps a reference count for each asset:

- `Load` acquires and `Release` releases. Scenes and bundles call them when they load and unload.
- Loading an asset also acquires its dependencies.
- When an asset's count reaches zero, it unloads, and its GPU slots are released through the pools as usual.
- `Get` returns a plain pointer, valid for as long as the asset stays loaded.
- Components hold `AssetHandle<T>`, which is plain data, can be serialized, and keeps nothing alive.
- The render thread never sees asset objects, only the GPU handles in the packet.

This replaces "lifetime = `SharedPtr<Asset>`", so `Asset` no longer derives from `SharedResource`. Keeping both would
mean two reference counts that can disagree. Naughty Dog goes further and loads and unloads whole level packs with no per-asset counts at all, which is
worth keeping in mind if bundles become the unit of loading.

### Dependencies and readiness

A material is Ready once its own data is. It doesn't wait for its textures, because each texture falls back on its
own. That avoids chains where one slow texture holds back everything above it. Since materials hold bindless indices,
how a material picks up a texture that becomes Ready later is an open question.

### Frame extraction

`ExtractToFramePacket` should get a GPU handle (or the fallback) for an `AssetHandle<T>` without `SharedPtr` reference
counting, and should check for missing meshes. A lookup per draw is fine for now. Once the ECS exists, render components
can cache the GPU handle they resolved, along with a generation number that tells them when to look it up again.

## Async and the transfer queue

1. **Main thread**: `Load` sets the asset to Queued (unless it's already loaded or on its way), records the cooked path
   and the loader, and kicks a job.
2. **Job worker**: reads and parses the cooked bytes into a `LoadedAsset`, then pushes it onto the result ring.
3. **Main thread, while draining**: creates the pool slot, copies the data into the staging ring, and records copies on
   a transfer command buffer, ending with a **release** barrier from the transfer family to the graphics family.
   Submitting on `QueueType::Transfer` returns the timeline value `T`.
4. **Render thread**: before the asset's first use, it records the matching **acquire** barrier on graphics, and the
   frame's graphics submit waits on the transfer timeline reaching at least `T` (through `SubmitDesc::Waits`).
5. **Main thread, later frames**: once the transfer timeline reaches `T`, the asset is Ready and its handle stops
   resolving to the fallback.

Details:

- **No transfer-only queue family**: when `RenderDevice` maps Transfer onto Graphics, the two `GetQueueFamily` results
  are equal. In that case skip the ownership barriers and keep only the timeline wait.
- **Buffers vs images**: buffers can use `VK_SHARING_MODE_CONCURRENT` across both families and skip ownership
  transfers, which is generally free for buffers. Images stay exclusive and use the release/acquire pair, because
  concurrent images can lose compression on some hardware.
- **Staging**: a fixed-size staging ring, the same idea as `GPUArenaAllocator` but reclaimed by the transfer timeline
  instead of by frame retirement. Assets bigger than the ring are split across several submits.
- **Upload budget**: cap the bytes submitted each frame so a burst of loads doesn't cause a hitch.
- **`GPUUploader`**: it becomes the transfer-queue uploader, with an API that never blocks and returns the timeline
  value. Today's blocking path stays for startup and tests.
- **Uploading from workers**: recording uploads on worker threads (one command pool each) is a later step, if the main
  thread ever turns out to be the bottleneck.

## Packaging

```
Header   { Magic, Version, EntryCount }
TOC      { AssetID, Type, Offset, Size, CookKey } × EntryCount, sorted by ID
Blobs    cooked bytes, each one aligned
```

- Loaders take a `std::span<const std::byte>` and don't care where the bytes came from. The loose `Cache/Cooked`
  folder and a `.pak` are just two `IAssetSource` implementations.
- Start with one pak for the engine and one for the project. Splitting by level or bundle (Naughty Dog's per-level
  packs, UE's chunks) comes when there are levels to split by.
- Alignment is a pack-time setting: 16 bytes to start with, 4 KB if unbuffered reads are ever added.
- KTX2's own zstd compression covers textures. Compressing other blobs with LZ4 or zstd can come later.

## Migration from what's here

1. Add `AssetID` and `AssetHandle<T>`. `Entity::MeshID` and `TextureID` become handles, `HashToUUID` goes, and
   `LoadAsset`, `GetAsset` and `UnloadAsset` become `Load`, `Get` and `Release`, taking handles.
2. `Asset` keeps its ID and type. The name and path move into the registry (the debug name comes from there).
3. `TextureHandler` splits in two. Decoding (`TextureLoader`) moves into `StbImporter`, the conversion into `TextureCooker`, and uploading moves into
   the texture loader.
4. `MeshAssetHandler` becomes the mesh loader. `MeshAsset` stops keeping its `MeshData` once the mesh uploads from a
   cooked file, since a reload can then read that file again.
5. `RenderManager::RegisterAssetHandlers` registers the mesh and texture asset types with their loaders, and their
   importers outside Dist.
6. Sandbox's `TestMesh` becomes a transient asset, and `TestTexture` gets `box.jpg` through `FindOrImport` and then
   `Load`.
7. `ExtractToFramePacket` stops copying `SharedPtr`s and checks for missing meshes.

## Phases and tests

| Phase | Scope | Tests |
|---|---|---|
| 1. Identity and registry | `AssetID`, `AssetHandle<T>`, reading and writing the `AssetFile` header and source block, registry scan and cache, `AssetManager`'s `Load`/`Get`/`Release` taking handles, debug panel, console commands. Loading stays synchronous through today's handlers, which now get their paths from the registry. | Unit: ID generation (no zero, no repeats over many IDs); `AssetFile` header and source round-trip, including without a `Source` block; the scan reads headers without needing any registered types; registry scan in a temp folder covering add, rename, delete and a copied duplicate ID; cache invalidated by last-modified time and size; `Load`/`Release` reference counting, with the asset unloading at zero. |
| 2. Import and cook | `Import`, `Reimport`, `FindOrImport`; `IAssetImporter`, `StbImporter`, `KtxImporter`, `GltfImporter`, `TextureCooker`, `MeshCooker`, `CookFromProperties`, `AssetProperties`, `IsCookableAsset` and `RegisterAssetType<T>`; texture import settings, with defaults from the file and the name; png/jpg and ktx → KTX2 RGBA8 with mips; glTF → mesh; cook key; cook on demand; loaders read cooked bytes. | Unit, using in-memory `SourceFile`s: cook key changes with each input and stays the same otherwise; cooking twice from the same asset file and source gives identical bytes; an asset file copied under a new ID cooks to the same bytes; each properties struct round-trips through `Write` and `Read`; properties with a missing key `Read` to defaults; an asset file with no `Properties` block reads as all defaults; a value that won't parse keeps its default; an asset file whose properties don't match its sub-path (a mesh's properties on a png) fails the cook with an `ImportError`; `TextureCooker` driven directly from hand-built `DecodedTexture`s picks R8, RG8 or RGBA8 by format and usage, and builds the right mip chain; a png decodes to R8, RG8 or RGBA8 by its channel count; an image embedded in a `.glb` cooks to the same bytes as the same image as a png; a `TextureCooker` version bump changes the cook key of textures from every format, and an importer version bump only changes its own format's; reordering keys doesn't change the cook key; re-importing keeps an edited `Properties` block; usage guessed from name suffixes and from glTF material slots; importing a source twice gives the same IDs; glTF re-import keeps IDs by `SubPath`; glTF `SubPath`s use the name, and fall back to the index when it's missing or repeated; an external image becomes its own texture asset shared by every glTF that names it; `FindOrImport` returns existing IDs; `Load` on a path that was never imported fails instead of importing; mesh and KTX2 cooked round-trips. |
| 3. Async | State machine, load jobs, result ring, transfer-queue uploads, fallbacks, upload budget. | Unit: state machine with a fake loader; unloading mid-load. Stress: many requests at once from several threads. Gpu: transfer upload with ownership transfer, readiness tracked by timeline. |
| 4. Authored types | `AssetManager` cooking asset files with no source through `CookFromProperties`, material serializer, then scene and prefab once the ECS exists. | Unit: round-trip; a reference with a lost ID found again through its `Hint`. |
| 5. Packaging | `IAssetSource` for paks, a pack step in `Build.py`, Dist loads only from paks. | Unit: pack and read back round-trip; TOC lookup; a missing ID resolves to the fallback. |
| Later | BCn compression, `.blend` importer, hot reload, per-level bundles, import rules file, properties inspector, normal-map detection | |

## Open questions

1. **File extensions**: one per type (`.ctex`, `.cmesh`, `.cmat`, `.cscene`), which makes the type visible in Explorer
   and before parsing, or a single `.casset` like UE's `.uasset`? This doc assumes one per type.
2. **Text format library**: rapidyaml (much faster), yaml-cpp (what Ember used), or JSON? None of them is vendored yet.
   The library shows up in `AssetManager`'s file reading and writing and in each type's `Read` and `Write` (a
   `YamlReader` helper can keep it out of those). rapidyaml's non-owning nodes are fine, since no node outlives the call
   that parsed it. yaml-cpp reports errors by throwing, where Candle uses `std::expected`. It still comes first, because
   no asset file can be written without it.
3. **`AssetType::Model`**: keep it as a list of mesh and material pairs, or replace it with Prefab once the ECS exists?
4. **BC7 encoder**: bc7enc_rdo, ISPC Texture Compressor or Compressonator, and in which phase BCn arrives.
5. **Source location**: source files next to their asset files, or a separate `Source/` tree? And Git LFS from the
   start?
6. **Late textures in materials**: how a material whose GPU data holds bindless indices picks up a texture that becomes
   Ready after it. Rewrite the material's GPU data, or resolve the indices when extracting the frame?

## Further reading

- Jason Gregory, *Game Engine Architecture*, chapter 7, especially the Naughty Dog resource database and why it moved
  off MySQL.
- Ludovic Chabant, [*A Tale of Three Data Schemas*](https://ea.com/frostbite/news/a-tale-of-three-data-schemas)
  (GDC 2018, Frostbite), and [notes on the talk](https://victorstepanov.github.io/tools-tutorial-day-a-tale-of-three-data-schemas).
- Jason Gregory, [*Large-scale Systems Architecture*](https://guide.handmadehero.org/hmcon/2016/05) (Handmade Hero 2016).
- Unity manual: Asset Database, and Asset Metadata (`.meta` files).
- Unreal docs: Asset Registry, Derived Data Cache, Redirectors.
- Godot blog: the UID changes in Godot 4.4.
