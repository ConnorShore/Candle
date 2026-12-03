#include "cdlpch.h"
#include "Candle/Platform/Platform.h"

#ifndef CDL_PLATFORM_WINDOWS
#error "WindowsPlatformFileSystem.cpp is Windows-only."
#endif

#include <Windows.h>

namespace Candle {

	namespace {
		constexpr std::string_view kUtf8Bom = "\xEF\xBB\xBF";

		// RAII wrapper for a Windows HANDLE. Templated on the close call because it differs by kind: CloseHandle on a find
		// handle fails and leaks it. Some APIs fail with null and others with INVALID_HANDLE_VALUE, so neither is closed
		template<auto CloseFn>
		struct ScopedHandle {
			HANDLE Handle;

			ScopedHandle(HANDLE h) : Handle(h) {}
			~ScopedHandle() {
				if (Handle != nullptr && Handle != INVALID_HANDLE_VALUE)
					CloseFn(Handle);
			}

			// Delete copy constructor and assignment operator to prevent copying
			ScopedHandle(const ScopedHandle&) = delete;
			ScopedHandle& operator=(const ScopedHandle&) = delete;
		};

		using ScopedWinHandle = ScopedHandle<::CloseHandle>;
		using ScopedFindHandle = ScopedHandle<::FindClose>;

		FileError LastFileError()
		{
			const DWORD osError = ::GetLastError();
			switch (osError)
			{
			case ERROR_FILE_NOT_FOUND:
			case ERROR_PATH_NOT_FOUND:		return { FileErrorCode::NotFound, osError };
			case ERROR_ACCESS_DENIED:		return { FileErrorCode::AccessDenied, osError };
			case ERROR_SHARING_VIOLATION:
			case ERROR_LOCK_VIOLATION:		return { FileErrorCode::SharingViolation, osError };
			default:						return { FileErrorCode::IO, osError };
			}
		}

		// Templated on the container so ReadTextFile reads straight into a std::string, with no copy out of a byte vector.
		template<typename Container>
		std::expected<Container, FileError> ReadWholeFile(const std::filesystem::path& path)
		{
			CDL_PROFILE_SCOPE("Platform::ReadWholeFile");

			HANDLE hRawFile = ::CreateFileW(
				path.c_str(),
				GENERIC_READ,
				FILE_SHARE_READ,        // Allow other processes to read concurrently
				nullptr,
				OPEN_EXISTING,          // Fail if the file doesn't exist
				FILE_ATTRIBUTE_NORMAL,
				nullptr
			);

			if (hRawFile == INVALID_HANDLE_VALUE)
				return std::unexpected(LastFileError());

			ScopedWinHandle scopedHandle(hRawFile); // Ensure the handle is closed when going out of scope

			// Get the exact file size safely
			LARGE_INTEGER fileSize;
			if (!::GetFileSizeEx(scopedHandle.Handle, &fileSize))
				return std::unexpected(LastFileError());

			// A runtime error, not an assert: the size comes from the disk, and the cast below would truncate it.
			if (fileSize.QuadPart > MAXDWORD)
				return std::unexpected(FileError{ FileErrorCode::TooLarge, 0 });
			CDL_PROFILE_SCOPE_METADATA(static_cast<uint64_t>(fileSize.QuadPart));

			// Pre-allocate buffer matching file size
			Container buffer(static_cast<size_t>(fileSize.QuadPart), typename Container::value_type{});
			DWORD bytesRead = 0;

			// Read file contents into buffer
			BOOL success = ::ReadFile(
				scopedHandle.Handle,
				buffer.data(),
				static_cast<DWORD>(buffer.size()),
				&bytesRead,
				nullptr
			);

			if (!success)
				return std::unexpected(LastFileError());

			if (bytesRead != static_cast<DWORD>(buffer.size()))
				return std::unexpected(FileError{ FileErrorCode::IO, ERROR_HANDLE_EOF });

			return buffer;
		}

		bool DirectoryExists(const wchar_t* path) 
		{
			DWORD attributes = GetFileAttributesW(path);

			// Check if the path is valid and corresponds to a directory
			return (attributes != INVALID_FILE_ATTRIBUTES &&
				(attributes & FILE_ATTRIBUTE_DIRECTORY));
		}
	}

	bool Platform::FileExists(const std::filesystem::path& path)
	{
		DWORD attributes = GetFileAttributesW(path.c_str());
		return (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY));
	}

	std::expected<std::vector<std::byte>, FileError> Platform::ReadFile(const std::filesystem::path& path)
	{
		return ReadWholeFile<std::vector<std::byte>>(path);
	}

	std::expected<std::string, FileError> Platform::ReadTextFile(const std::filesystem::path& path)
	{
		auto text = ReadWholeFile<std::string>(path);

		// Editors (Visual Studio among them) can save UTF-8 with a byte-order mark; it marks the encoding, it isn't text.
		if (text && text->starts_with(kUtf8Bom))
			text->erase(0, kUtf8Bom.size());

		return text;
	}

	std::expected<void, FileError> Platform::WriteFile(const std::filesystem::path& path, std::span<const std::byte> data)
	{
		// Before the open, because CREATE_ALWAYS truncates the existing file as it opens it.
		if (data.size() > MAXDWORD)
			return std::unexpected(FileError{ FileErrorCode::TooLarge, 0 });

		// Open/Create the file using Unicode variant CreateFileW
		HANDLE hRawFile = ::CreateFileW(
			path.c_str(),
			GENERIC_WRITE,
			0,                      // No sharing
			nullptr,                // Default security
			CREATE_ALWAYS,          // Overwrite existing / create new
			FILE_ATTRIBUTE_NORMAL,
			nullptr
		);

		if (hRawFile == INVALID_HANDLE_VALUE)
			return std::unexpected(LastFileError());

		ScopedWinHandle scopedHandle(hRawFile); // Ensure the handle is closed when going out of scope

		DWORD bytesWritten = 0;

		// Perform the synchronous write operation
		BOOL success = ::WriteFile(
			scopedHandle.Handle,
			data.data(),
			static_cast<DWORD>(data.size()),
			&bytesWritten,
			nullptr
		);

		if (!success)
			return std::unexpected(LastFileError());

		if (bytesWritten != static_cast<DWORD>(data.size()))
			return std::unexpected(FileError{ FileErrorCode::IO, ERROR_WRITE_FAULT });

		return {};
	}

	std::expected<void, FileError> Platform::CreateDirectories(const std::filesystem::path& path)
	{
		std::filesystem::path currPath = "";
		for (const auto& curDir : path)
		{
			currPath = currPath / curDir;

			LPCWSTR dir = currPath.c_str();
			if (DirectoryExists(dir))
				continue;

			if (!::CreateDirectoryW(dir, NULL))
			{
				if (::GetLastError() == ERROR_ALREADY_EXISTS && DirectoryExists(dir))
					continue;

				return std::unexpected(LastFileError());
			}
		}

		return {};
	}

	std::expected<std::vector<std::filesystem::path>, FileError> Platform::ListFilesRecursive(const std::filesystem::path& directory)
	{
		std::vector<std::filesystem::path> files;
		std::vector<std::filesystem::path> pending{ directory };
		while (!pending.empty())
		{
			const std::filesystem::path current = std::move(pending.back());
			pending.pop_back();

			// Basic info skips looking up the 8.3 short name of every entry
			WIN32_FIND_DATAW findData;
			ScopedFindHandle find(::FindFirstFileExW((current / L"*").c_str(), FindExInfoBasic, &findData, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH));
			if (find.Handle == INVALID_HANDLE_VALUE)
				return std::unexpected(LastFileError());

			do
			{
				const std::wstring_view name = findData.cFileName;
				if (name == L"." || name == L"..")
					continue;

				if (!(findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
					files.push_back(current / findData.cFileName);
				else if (!(findData.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))	// A junction can point back up the tree
					pending.push_back(current / findData.cFileName);
			} while (::FindNextFileW(find.Handle, &findData));

			if (::GetLastError() != ERROR_NO_MORE_FILES)
				return std::unexpected(LastFileError());
		}

		return files;
	}

	std::filesystem::path Platform::GetExecutableDirectory()
	{
		// Wide and growable, since the path can be non-ASCII and longer than MAX_PATH
		std::wstring buffer(MAX_PATH, L'\0');
		while (true)
		{
			const DWORD written = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
			if (written == 0)
				CDL_CORE_PANIC(LogChannel::FileSystem,"GetModuleFileNameW failed with error {}", ::GetLastError());

			// A full buffer means the path was truncated
			if (written < buffer.size())
			{
				buffer.resize(written);
				return std::filesystem::path(buffer).parent_path();
			}
			buffer.resize(buffer.size() * 2);
		}
	}

}