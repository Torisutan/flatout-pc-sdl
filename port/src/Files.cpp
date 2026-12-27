// Files and folders.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#include "Port.h"
#include "Handles.h"
#ifdef __PSP__
#include <mutex>
#include "../psp/sleep.h"
#endif

static bool Exists(const std::string &path)
{
	struct stat status;
	return stat(path.c_str(), &status) == 0;
}

std::string FindPath(const char *name)
{
	std::string path(name);
	for (char &c : path)
	{
		if (c == '\\')
			c = '/';
	}
	path = GetFolderOf(path) + path;
#ifdef _WIN32
	return path;		// Windows does not care about upper and lower case itself
#endif
	if (Exists(path))
		return path;
	std::string found = path[0] == '/' ? "/" : "";
	size_t start = 0;
	while (start < path.size())
	{
		size_t end = path.find('/', start);
		if (end == std::string::npos)
			end = path.size();
		std::string part = path.substr(start, end - start);
		if (!part.empty())
		{
			if (!Exists(found + part))
			{
				DIR *folder = opendir(found.empty() ? "." : found.c_str());
				if (folder)
				{
					while (dirent *entry = readdir(folder))
					{
						if (!strcasecmp(entry->d_name, part.c_str()))
						{
							part = entry->d_name;
							break;
						}
					}
					closedir(folder);
				}
			}
			found += part;
			if (end < path.size())
				found += '/';
		}
		start = end + 1;
	}
	return found;
}

// The game goes on with a file it could not open, as Windows only reports an error for it. -1 does the same here
static int GetFile(HANDLE handle)
{
	if (!handle || handle == INVALID_HANDLE_VALUE)
		return -1;
	FileHandle *file = static_cast<FileHandle *>((Handle *)handle);
#ifdef __PSP__
	static std::mutex s_mutex;
	std::lock_guard<std::mutex> lock(s_mutex);
	if (file->m_numSleeps != GetNumSleeps())
	{
		file->m_numSleeps = GetNumSleeps();
		close(file->m_file);
		file->m_file = open(file->m_path.c_str(), file->m_flags, 0666);
		for (int i = 0; file->m_file < 0 && i < 100; i++)		// the memory stick takes a while
		{
			usleep(100000);
			file->m_file = open(file->m_path.c_str(), file->m_flags, 0666);
		}
		lseek(file->m_file, file->m_position, SEEK_SET);
	}
#endif
	return file->m_file;
}
// Where the next reading or writing starts
#ifdef __PSP__
static void KeepPosition(HANDLE handle, off_t position)
{
	if (handle && handle != INVALID_HANDLE_VALUE)
		static_cast<FileHandle *>((Handle *)handle)->m_position = position;
}
static void MovePosition(HANDLE handle, off_t distance)
{
	if (handle && handle != INVALID_HANDLE_VALUE)
		static_cast<FileHandle *>((Handle *)handle)->m_position += distance;
}
#else
static void KeepPosition(HANDLE, off_t) {}
static void MovePosition(HANDLE, off_t) {}
#endif

extern "C"
{
int _stat(const char *name, struct _stat *status)
{
	struct stat result;
	if (stat(FindPath(name).c_str(), &result))
		return -1;
	status->st_size = result.st_size;
	return 0;
}

HANDLE CreateFileA(LPCSTR name, DWORD access, DWORD, SECURITY_ATTRIBUTES *, DWORD disposition, DWORD, HANDLE)
{
	int flags = (access & GENERIC_WRITE) ? ((access & GENERIC_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
	if (disposition == CREATE_ALWAYS)
		flags |= O_CREAT | O_TRUNC;
	else if (disposition == CREATE_NEW)
		flags |= O_CREAT | O_EXCL;
	else if (disposition == OPEN_ALWAYS)
		flags |= O_CREAT;
	std::string path = FindPath(name);
	int file = open(path.c_str(), flags | O_CLOEXEC, 0666);
	if (file < 0)
	{
		if (access & GENERIC_WRITE)
			ReportWriteError(path, errno);
		SetLastError(errno);
		return INVALID_HANDLE_VALUE;
	}
	FileHandle *handle = new FileHandle(file);
#ifdef __PSP__
	handle->m_path = path;
	handle->m_flags = (flags & ~(O_CREAT | O_TRUNC | O_EXCL)) | O_CLOEXEC;
	handle->m_numSleeps = GetNumSleeps();
#endif
	return handle;
}

// Reads with an OVERLAPPED are finished when the function returns, which the game allows for
BOOL ReadFile(HANDLE handle, LPVOID buffer, DWORD size, LPDWORD done, LPOVERLAPPED overlapped)
{
	int file = GetFile(handle);
#ifdef __PSP__
	unsigned int numSleeps = GetNumSleeps();
#endif
	DWORD total = 0;
	if (done)
		*done = 0;
	while (total < size)
	{
		ssize_t result = overlapped ? pread(file, (char *)buffer + total, size - total, (off_t)overlapped->Offset + total)
			: read(file, (char *)buffer + total, size - total);
		if (result < 0 && errno == EINTR)
			continue;
#ifdef __PSP__
		if (result < 0 && WaitForSleep(numSleeps))
		{
			numSleeps = GetNumSleeps();
			file = GetFile(handle);
			if (!overlapped)
				lseek(file, static_cast<FileHandle *>((Handle *)handle)->m_position + total, SEEK_SET);
			continue;
		}
#endif
		if (result < 0)
		{
			SetLastError(errno);
			return FALSE;
		}
		if (result == 0)
			break;
		total += result;
	}
	if (done)
		*done = total;
	if (overlapped)
		overlapped->InternalHigh = total;
	else
		MovePosition(handle, total);
	return TRUE;
}

BOOL WriteFile(HANDLE handle, LPCVOID buffer, DWORD size, LPDWORD done, LPOVERLAPPED)
{
	int file = GetFile(handle);
	DWORD total = 0;
	if (done)
		*done = 0;
	while (total < size)
	{
		ssize_t result = write(file, (const char *)buffer + total, size - total);
		if (result < 0 && errno == EINTR)
			continue;
		if (result < 0)
		{
			if (file >= 0)		// else opening it has been reported
				ReportWriteError("", errno);
			SetLastError(errno);
			return FALSE;
		}
		total += result;
	}
	if (done)
		*done = total;
	MovePosition(handle, total);
	return TRUE;
}

DWORD SetFilePointer(HANDLE handle, LONG distance, LONG *, DWORD method)
{
	off_t result = lseek(GetFile(handle), distance, method == FILE_BEGIN ? SEEK_SET : method == FILE_END ? SEEK_END : SEEK_CUR);
	if (result >= 0)
		KeepPosition(handle, result);
	return result < 0 ? INVALID_SET_FILE_POINTER : (DWORD)result;
}

DWORD GetFileSize(HANDLE handle, LPDWORD high)
{
	struct stat status;
	if (fstat(GetFile(handle), &status))
		return INVALID_FILE_SIZE;
	if (high)
		*high = 0;
	return status.st_size;
}

BOOL GetOverlappedResult(HANDLE, LPOVERLAPPED overlapped, LPDWORD done, BOOL)
{
	*done = overlapped->InternalHigh;
	return TRUE;
}

BOOL DeleteFileA(LPCSTR name) { return unlink(FindPath(name).c_str()) == 0; }
BOOL CreateDirectoryA(LPCSTR name, SECURITY_ATTRIBUTES *) { return mkdir(FindPath(name).c_str(), 0777) == 0; }
BOOL SetCurrentDirectoryA(LPCSTR name) { return chdir(FindPath(name).c_str()) == 0; }

struct FindHandle : Handle
{
	std::vector<std::string> m_names;
	std::string m_folder;
	size_t m_next = 0;
};

HANDLE FindFirstFileA(LPCSTR pattern, WIN32_FIND_DATAA *data)
{
	std::string path = FindPath(pattern);
	size_t slash = path.rfind('/');
	FindHandle *find = new FindHandle;
	find->m_folder = slash == std::string::npos ? "." : path.substr(0, slash);
	std::string wanted = slash == std::string::npos ? path : path.substr(slash + 1);
	if (DIR *folder = opendir(find->m_folder.c_str()))
	{
		while (dirent *entry = readdir(folder))
		{
			if (fnmatch(wanted.c_str(), entry->d_name, FNM_CASEFOLD) == 0)
				find->m_names.push_back(entry->d_name);
		}
		closedir(folder);
	}
	// NTFS gives them in the order of the alphabet
	std::sort(find->m_names.begin(), find->m_names.end(), [](const std::string &a, const std::string &b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
	if (!FindNextFileA((Handle *)find, data))
	{
		delete find;
		return INVALID_HANDLE_VALUE;
	}
	return (Handle *)find;
}

BOOL FindNextFileA(HANDLE handle, WIN32_FIND_DATAA *data)
{
	FindHandle *find = static_cast<FindHandle *>((Handle *)handle);
	if (find->m_next >= find->m_names.size())
		return FALSE;
	const std::string &name = find->m_names[find->m_next++];
	memset(data, 0, sizeof(*data));
	snprintf(data->cFileName, sizeof(data->cFileName), "%s", name.c_str());
	struct stat status;
	if (stat((find->m_folder + "/" + name).c_str(), &status) == 0)
	{
		data->nFileSizeLow = status.st_size;
		data->dwFileAttributes = S_ISDIR(status.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
	}
	return TRUE;
}

BOOL FindClose(HANDLE find) { return CloseHandle(find); }

DWORD GetModuleFileNameA(HMODULE, LPSTR name, DWORD size)
{
	char folder[4096];
	if (!getcwd(folder, sizeof(folder)))
		return 0;
	int length = snprintf(name, size, "%s/flatout.exe", folder);
	return length < (int)size ? length : size;
}
}
