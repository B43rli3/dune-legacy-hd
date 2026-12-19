/*
 *  This file is part of Dune Legacy.
 *
 *  Dune Legacy is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Dune Legacy is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with Dune Legacy.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <FileClasses/Pakfile.h>
#include <misc/exceptions.h>
#include <misc/SDL2pp.h>

#include <stdlib.h>
#include <string>


/// Constructor for Pakfile
/**
    The PAK-File to be read/write is specified by the pakfilename-parameter. If write==false the file is opened for
    read-only and is closed in the destructor. If write==true the file is opened write-only and written out in the
    destructor.
    \param pakfilename  Filename of the *.pak-File.
    \param write        Specified if the PAK-File is opened for reading or writing (default is false).
*/
Pakfile::Pakfile(const std::string& pakfilename, bool write)
 : write(write), fPakFile(nullptr), filename(pakfilename), writeOutData(nullptr), numWriteOutData(0) {

    if(write == false) {
        // Open for reading
        if( (fPakFile = SDL_IOFromFile(filename.c_str(), "rb")) == nullptr) {
            THROW(std::invalid_argument, "Pakfile::Pakfile(): Cannot open " + pakfilename + "!");
        }

        try {
            readIndex();
        } catch (std::exception&) {
            SDL_CloseIO(fPakFile);
            throw;
        }
    } else {
        // Open for writing
        if( (fPakFile = SDL_IOFromFile(filename.c_str(), "wb")) == nullptr) {
            THROW(std::invalid_argument, "Pakfile::Pakfile(): Cannot open " + pakfilename + "!");
        }
    }
}

/// Destructor
/**
    Closes the filehandle and releases all memory.
*/
Pakfile::~Pakfile()
{
    if(write == true) {
        // calculate header size
        int headersize = 0;
        for(unsigned int i = 0; i < fileEntries.size(); i++) {
            headersize += 4;
            headersize += fileEntries[i].filename.length() + 1;
        }
        headersize += 4;

        // write out header
        for(unsigned int i = 0; i < fileEntries.size(); i++) {
            #if SDL_BYTEORDER == SDL_BIG_ENDIAN
            Uint32 startoffset = SDL_Swap32(fileEntries[i].startOffset + headersize);
            #else
            Uint32 startoffset = fileEntries[i].startOffset + headersize;
            #endif
            sdl3::writeIO(fPakFile,(char*) &startoffset,sizeof(Uint32),1);
            sdl3::writeIO(fPakFile,fileEntries[i].filename.c_str(), fileEntries[i].filename.length() + 1,1);
        }
        Uint32 tmp = 0;
        sdl3::writeIO(fPakFile,(char*) &tmp, sizeof(Uint32), 1);

        // write out data
        sdl3::writeIO(fPakFile,writeOutData,numWriteOutData,1);
    }

    if(fPakFile != nullptr) {
        SDL_CloseIO(fPakFile);
    }

    if(writeOutData != nullptr) {
        free(writeOutData);
        writeOutData = nullptr;
        numWriteOutData = 0;
    }
}

/// Returns the name of the nth file in this pak-File.
/**
    Returns the name of the nth file in this pak-File. index specifies which file.
    \param  index   Index in pak-File
    \return name of the file specified by index
*/
const std::string& Pakfile::getFilename(unsigned int index) const {
    if(index >= fileEntries.size()) {
        THROW(std::invalid_argument, "Pakfile::getFilename(%ud): This Pakfile has only %ud entries!", index, fileEntries.size());
    }

    return fileEntries[index].filename;
}

/// Adds a file to this PAK-File
/**
    This methods adds the SDL_RWop File to this PAK-File. The used name is specified by filename. If the Pakfile
    is read-only this method has no effect.
    \param  rwop        Data to add (the SDL_RWop can be read-only but must support seeking)
    \param  filename    This is the filename the data is added with
*/
void Pakfile::addFile(SDL_IOStream* rwop, const std::string& filename) {
    if(write == false) {
        THROW(std::runtime_error, "Pakfile::addFile(): Pakfile is opened for read-only!");
    }

    if(rwop == nullptr) {
        THROW(std::invalid_argument, "Pakfile::addFile(): rwop==nullptr is not allowed!");
    }


    size_t filelength = static_cast<size_t>(SDL_GetIOSize(rwop));

    char* extendedBuffer;
    if((extendedBuffer = (char*) realloc(writeOutData,numWriteOutData+filelength)) == nullptr) {
        throw std::bad_alloc();
    } else {
        writeOutData = extendedBuffer;
    }

    if(sdl3::readIO(rwop,writeOutData + numWriteOutData,1,filelength) != filelength) {
        // revert the buffer to the original size
        char* shrinkedBuffer;
        if((shrinkedBuffer = (char*) realloc(writeOutData,numWriteOutData)) == nullptr) {
            // shrinking the buffer should not fail
            THROW(std::runtime_error, "Pakfile::addFile(): realloc failed!");
        }
        writeOutData = shrinkedBuffer;
        THROW(std::runtime_error, "Pakfile::addFile(): SDL_ReadIO failed!");
    }

    PakFileEntry newPakFileEntry;
    newPakFileEntry.startOffset = numWriteOutData;
    newPakFileEntry.endOffset = numWriteOutData + filelength - 1;
    newPakFileEntry.filename = filename;

    fileEntries.push_back(newPakFileEntry);

    numWriteOutData += filelength;

    SDL_SeekIO(rwop,0,SDL_IO_SEEK_SET);
}

/// Opens a file in this PAK-File.
/**
    This method opens the file specified by filename. It is only allowed if the Pakfile is opened for reading.
    The returned SDL_IOStream-structure can be used readonly with SDL_ReadIO, SDL_GetIOSize, SDL_SeekIO and SDL_CloseIO. No writing
    is supported.<br>
    NOTICE: The returned SDL_IOStream-Structure is only valid as long as this Pakfile-Object exists. It gets
    invalid as soon as Pakfile:~Pakfile() is executed.
    \param  filename    The name of this file
    \return SDL_IOStream for this file
*/
sdl2::RWops_ptr Pakfile::openFile(const std::string& filename) {
    if(write == true) {
        THROW(std::runtime_error, "Pakfile::openFile(): Writing files is not supported!");
    }

    // find file
    int index = -1;
    for(unsigned int i=0;i<fileEntries.size();i++) {
        if(filename == fileEntries[i].filename) {
            index = i;
            break;
        }
    }

    if(index == -1) {
        THROW(io_error, "Pakfile::openFile(): Cannot find file with name '%s' in this PAK file!", filename.c_str());
    }

    RWopData* pRWopData = new RWopData();
    pRWopData->curPakfile = this;
    pRWopData->fileOffset = 0;
    pRWopData->fileIndex = index;

    SDL_IOStreamInterface iface;
    SDL_INIT_INTERFACE(&iface);
    iface.size = Pakfile::SizeFile;
    iface.seek = Pakfile::SeekFile;
    iface.read = Pakfile::ReadFile;
    iface.write = Pakfile::WriteFile;
    iface.close = Pakfile::CloseFile;

    SDL_IOStream* pRWop = SDL_OpenIO(&iface, pRWopData);
    if(pRWop == nullptr) {
        delete pRWopData;
        throw std::bad_alloc();
    }

    return sdl2::RWops_ptr{ pRWop };
}

bool Pakfile::exists(const std::string& filename) const {
    for(unsigned int i=0;i<fileEntries.size();i++) {
        if(filename == fileEntries[i].filename) {
            return true;
        }
    }

    return false;
}


size_t SDLCALL Pakfile::ReadFile(void* userdata, void* ptr, size_t size, SDL_IOStatus* status) {
    RWopData* pRWopData = static_cast<RWopData*>(userdata);
    if((pRWopData == nullptr) || (ptr == nullptr)) {
        *status = SDL_IO_STATUS_ERROR;
        return 0;
    }

    Pakfile* pPakfile = pRWopData->curPakfile;
    if((pPakfile == nullptr) || (pRWopData->fileIndex >= pPakfile->fileEntries.size())) {
        *status = SDL_IO_STATUS_ERROR;
        return 0;
    }

    const PakFileEntry& entry = pPakfile->fileEntries[pRWopData->fileIndex];
    const uint64_t readstartoffset = static_cast<uint64_t>(entry.startOffset) + pRWopData->fileOffset;
    if(readstartoffset > entry.endOffset) {
        *status = SDL_IO_STATUS_EOF;
        return 0;
    }

    size_t bytes2read = size;
    if(readstartoffset + bytes2read > static_cast<uint64_t>(entry.endOffset) + 1) {
        bytes2read = static_cast<size_t>(static_cast<uint64_t>(entry.endOffset) + 1 - readstartoffset);
    }
    if(bytes2read == 0) {
        *status = SDL_IO_STATUS_EOF;
        return 0;
    }

    if(SDL_SeekIO(pPakfile->fPakFile, static_cast<Sint64>(readstartoffset), SDL_IO_SEEK_SET) < 0) {
        *status = SDL_IO_STATUS_ERROR;
        return 0;
    }

    const size_t bytesRead = SDL_ReadIO(pPakfile->fPakFile, ptr, bytes2read);
    pRWopData->fileOffset += bytesRead;
    if(bytesRead < size) {
        *status = SDL_IO_STATUS_EOF;
    }
    return bytesRead;
}

size_t SDLCALL Pakfile::WriteFile(void* /*userdata*/, const void* /*ptr*/, size_t /*size*/, SDL_IOStatus* status) {
    *status = SDL_IO_STATUS_READONLY;
    return 0;
}

Sint64 SDLCALL Pakfile::SizeFile(void* userdata) {
    RWopData* pRWopData = static_cast<RWopData*>(userdata);
    if(pRWopData == nullptr) {
        return -1;
    }
    Pakfile* pPakfile = pRWopData->curPakfile;
    if((pPakfile == nullptr) || (pRWopData->fileIndex >= pPakfile->fileEntries.size())) {
        return -1;
    }
    const PakFileEntry& entry = pPakfile->fileEntries[pRWopData->fileIndex];
    return static_cast<Sint64>(entry.endOffset - entry.startOffset + 1);
}

Sint64 SDLCALL Pakfile::SeekFile(void* userdata, Sint64 offset, SDL_IOWhence whence) {
    RWopData* pRWopData = static_cast<RWopData*>(userdata);
    const Sint64 fileSize = SizeFile(userdata);
    if(fileSize < 0) {
        return -1;
    }

    Sint64 newOffset;
    switch(whence) {
        case SDL_IO_SEEK_SET:   newOffset = offset; break;
        case SDL_IO_SEEK_CUR:   newOffset = static_cast<Sint64>(pRWopData->fileOffset) + offset; break;
        case SDL_IO_SEEK_END:   newOffset = fileSize + offset; break;
        default:                return SDL_SetError("Pakfile: invalid whence"), -1;
    }

    if(newOffset < 0 || newOffset > fileSize) {
        return SDL_SetError("Pakfile: seek outside of the file"), -1;
    }

    pRWopData->fileOffset = static_cast<size_t>(newOffset);
    return newOffset;
}

bool SDLCALL Pakfile::CloseFile(void* userdata) {
    delete static_cast<RWopData*>(userdata);
    return true;
}

void Pakfile::readIndex()
{
    while(1) {
        PakFileEntry newEntry;

        if(sdl3::readIO(fPakFile,(void*) &newEntry.startOffset, sizeof(newEntry.startOffset), 1) != 1) {
            THROW(std::runtime_error, "Pakfile::readIndex(): sdl3::readIO() failed!");
        }

        //pak-files are always little endian encoded
        newEntry.startOffset = SDL_Swap32LE(newEntry.startOffset);
        newEntry.endOffset = 0;

        if(newEntry.startOffset == 0) {
            break;
        }

        while(1) {
            char tmp;
            if(sdl3::readIO(fPakFile,&tmp,1,1) != 1) {
                THROW(std::runtime_error, "Pakfile::readIndex(): sdl3::readIO() failed!");
            }

            if(tmp == '\0') {
                break;
            } else {
                newEntry.filename += tmp;
            }
        }

        if(fileEntries.empty() == false) {
            fileEntries.back().endOffset = newEntry.startOffset - 1;
        }

        fileEntries.push_back(newEntry);
    }

    Sint64 filesize = SDL_GetIOSize(fPakFile);
    if(filesize < 0) {
        THROW(std::runtime_error, "Pakfile::readIndex(): SDL_GetIOSize() failed!");
    }

    fileEntries.back().endOffset = static_cast<size_t>(filesize) - 1;
}
