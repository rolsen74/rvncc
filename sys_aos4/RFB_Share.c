/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "RFB_Media.h"

#define __USE_INLINE__
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

int RVNCShareName(const uint8_t *name, unsigned int length)
{
	if (!length || length >= RVNC_MEDIA_NAME || name[0] == '.')
		return 0;
	for (unsigned int i = 0; i < length; ++i) {
		unsigned int c = name[i];
		if (c < 32 || c == 127 || c == '/' || c == '\\' || c == ':')
			return 0;
	}
	return 1;
}

int RVNCSharePath(char *path, const char *directory, const char *name)
{
	if (!*directory || strlen(directory) >= RVNC_MEDIA_PATH)
		return 0;
	strcpy(path, directory);
	return AddPart(path, name, RVNC_MEDIA_PATH);
}

int RVNCReadPathSetting(const char *name, char *path, unsigned int capacity)
{
	int length = GetVar(name, path, capacity, 0);
	int actual = IoErr();
	if (length >= 0 && (unsigned int)length < capacity && actual >= 0 && (unsigned int)actual < capacity)
		return length;
	path[0] = 0;
	return length < 0 && actual == ERROR_OBJECT_NOT_FOUND ? 0 : -1;
}

static int unused_path(const char *path)
{
	struct ExamineData *object = ExamineObjectTags(EX_StringName, path, EX_DataFields, EXF_TYPE, TAG_END);
	if (object) {
		FreeDosObject(DOS_EXAMINEDATA, object);
		return 0;
	}
	return IoErr() == ERROR_OBJECT_NOT_FOUND;
}

void RVNCReceiveCancel(RVNCReceive *receive)
{
	if (receive->file)
		Close(receive->file);
	if (receive->temporary[0])
		Delete(receive->temporary);
	if (receive->directory[0])
		Delete(receive->directory);
	memset(receive, 0, sizeof(*receive));
}

int RVNCReceiveStart(RVNCReceive *receive, const char *destination)
{
	if (receive->file || strlen(destination) >= RVNC_MEDIA_PATH || !unused_path(destination))
		return 0;
	strcpy(receive->destination, destination);
	char parent[RVNC_MEDIA_PATH];
	strcpy(parent, destination);
	parent[FilePart(parent) - parent] = 0;
	for (unsigned int attempt = 0; attempt < 8; ++attempt) {
		char name[48];
		snprintf(name, sizeof(name), ".rvnc-%lx-%u", (unsigned long)FindTask(NULL), attempt);
		if (!RVNCSharePath(receive->directory, parent, name)) {
			receive->directory[0] = 0;
			break;
		}
		BPTR directory = CreateDir(receive->directory);
		if (!directory) {
			receive->directory[0] = 0;
			continue;
		}
		UnLock(directory);
		if (RVNCSharePath(receive->temporary, receive->directory, "data"))
			receive->file = Open(receive->temporary, MODE_NEWFILE);
		if (receive->file)
			return 1;
		break;
	}
	RVNCReceiveCancel(receive);
	return 0;
}

int RVNCReceiveWrite(RVNCReceive *receive, const uint8_t *data, unsigned int size)
{
	return receive->file && Write(receive->file, data, size) == (int)size;
}

int RVNCReceiveFinish(RVNCReceive *receive)
{
	if (!receive->file)
		return 0;
	int closed = Close(receive->file);
	receive->file = 0;
	int done = closed && unused_path(receive->destination) &&
		Rename(receive->temporary, receive->destination);
	RVNCReceiveCancel(receive);
	return done;
}
