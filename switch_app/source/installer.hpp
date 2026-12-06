#pragma once

#include "types.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>

namespace xmb {

/**
 * Isolated content installer abstraction.
 *
 * - SdStagingInstaller:
 *     * Checks SD free space via statvfs("sdmc:/") before starting.
 *     * Streams Switch packages <= 4 GiB to <downloads>/<file>.part with HTTP Range resume.
 *     * Automatically uses standard Nintendo Switch Split-NSP format (00, 01, ... at 0xFFFF0000 bytes)
 *       when package size exceeds FAT32 4 GiB limit.
 *     * For Emulator ROMs, writes directly to sdmc:/roms/<platform>/<file>.
 * - NcmStreamingInstaller:
 *     * Hook for direct zero-duplication streaming into ncm / ns / es system services.
 */
class IContentInstaller {
public:
    virtual ~IContentInstaller() = default;

    virtual bool BeginPackage(const GameEntry& game, uint64_t& outResumeOffset, std::string& outError) = 0;
    virtual bool WriteChunk(const void* data, size_t size, std::string& outError) = 0;
    virtual bool Finalize(std::string& outError) = 0;
    virtual void Abort(bool deletePartial) = 0;
};

class SdStagingInstaller final : public IContentInstaller {
public:
    static constexpr uint64_t kFat32SplitLimit = 0xFFFF0000ULL; // 4 GiB - 64 KiB

    explicit SdStagingInstaller(std::string overrideDir = "");
    bool BeginPackage(const GameEntry& game, uint64_t& outResumeOffset, std::string& outError) override;
    bool WriteChunk(const void* data, size_t size, std::string& outError) override;
    bool Finalize(std::string& outError) override;
    void Abort(bool deletePartial) override;

private:
    bool OpenNextSplitPart(std::string& outError);
    static std::string SplitPartName(const std::string& dir, uint32_t idx);

    std::string targetDir_;
    FILE* file_ = nullptr;
    std::string partPath_;
    std::string finalPath_;
    bool splitMode_ = false;
    uint32_t splitIndex_ = 0;
    uint64_t currentPartBytes_ = 0;
};

class NcmStreamingInstaller final : public IContentInstaller {
public:
    bool BeginPackage(const GameEntry& game, uint64_t& outResumeOffset, std::string& outError) override;
    bool WriteChunk(const void* data, size_t size, std::string& outError) override;
    bool Finalize(std::string& outError) override;
    void Abort(bool deletePartial) override;

private:
    SdStagingInstaller fallbackStaging_;
    bool usingFallback_ = true;
    uint64_t bytesProcessed_ = 0;
};

std::unique_ptr<IContentInstaller> CreateInstaller(const GameEntry& game, bool directNcm);

} // namespace xmb
