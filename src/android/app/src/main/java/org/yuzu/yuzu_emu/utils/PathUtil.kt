// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

package org.yuzu.yuzu_emu.utils

import android.net.Uri
import android.provider.DocumentsContract
import java.io.File

object PathUtil {

    /**
     * Converts a content:// URI from the Storage Access Framework to a real filesystem path.
     */
    fun getPathFromUri(uri: Uri): String? {
        val docId = try {
            DocumentsContract.getTreeDocumentId(uri)
        } catch (_: Exception) {
            return null
        }

        if (docId.startsWith("primary:")) {
            val relativePath = docId.substringAfter(":")
            val primaryStoragePath = android.os.Environment.getExternalStorageDirectory().absolutePath
            return "$primaryStoragePath/$relativePath"
        }

        // external SD cards and other volumes)
        val storageIdString = docId.substringBefore(":")
        val removablePath = getRemovableStoragePath(storageIdString)
        if (removablePath != null) {
            return "$removablePath/${docId.substringAfter(":")}"
        }

        return null
    }

    /**
     * Converts a content:// URI of a single document to a real filesystem path, for the tools
     * that write next to a file (NUP packing, extraction and metadata edits). Returns null for
     * providers that expose no path.
     */
    fun getRealPathFromDocumentUri(uri: Uri): String? {
        if (uri.scheme == "file") {
            return uri.path
        }

        val docId = try {
            DocumentsContract.getDocumentId(uri)
        } catch (_: Exception) {
            try {
                DocumentsContract.getTreeDocumentId(uri)
            } catch (_: Exception) {
                return null
            }
        }

        val volume = docId.substringBefore(":", "")
        val relativePath = docId.substringAfter(":", "")
        if (relativePath.isEmpty()) {
            return null
        }

        val root = when (volume) {
            "primary" -> android.os.Environment.getExternalStorageDirectory().absolutePath
            else -> getRemovableStoragePath(volume) ?: return null
        }
        return "$root/$relativePath"
    }

    /**
     * Validates that a path is a valid, writable directory.
     * Creates the directory if it doesn't exist.
     */
    fun validateDirectory(path: String): Boolean {
        val dir = File(path)

        if (!dir.exists()) {
            if (!dir.mkdirs()) {
                return false
            }
        }

        return dir.isDirectory && dir.canWrite()
    }

    /**
     * Copies a directory recursively from source to destination.
     */
    fun copyDirectory(source: File, destination: File, overwrite: Boolean = true): Boolean {
        return try {
            source.copyRecursively(destination, overwrite)
            true
        } catch (_: Exception) {
            false
        }
    }

    /**
     * Checks if a directory has any content.
     */
    fun hasContent(path: String): Boolean {
        val dir = File(path)
        return dir.exists() && dir.listFiles()?.isNotEmpty() == true
    }


    fun truncatePathForDisplay(path: String, maxLength: Int = 40): String {
        return if (path.length > maxLength) {
            "...${path.takeLast(maxLength - 3)}"
        } else {
            path
        }
    }

    fun getRemovableStoragePath(idString: String): String? {
        val possibleMountPaths = listOf("/mnt/media_rw/$idString", "/storage/$idString")

        for (mountPath in possibleMountPaths) {
            val pathFile = File(mountPath);
            if (pathFile.exists()) {
                return pathFile.absolutePath
            }
        }

        return null
    }
}
