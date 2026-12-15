/**
 * @file TextureManager.cpp
 * @brief テクスチャの読み込みと管理（TextureManager）の実装
 */
#include "TextureManager.h"
#include "LoadTrace.h"
#include "AssetPack.h"
#include "DirectXTex.h"
#include "EngineAssert.h"
#include "Logger.h"
#include "PipelineHelper.h"
#include "SrvManager.h"
#include "StringUtility.h"
#include <algorithm>
#include <cctype>
#include <future>
#include <objbase.h>
#include <vector>

namespace engine::graphics {
namespace {
/**
 * @brief ファイルの更新日時を返す、取れない時は空の日時
 * @note 空の日時はどの更新日時よりも古いので取れなかったファイルは変更なしとして扱われる
 */
std::filesystem::file_time_type LastWriteTimeOrEmpty(const std::string& path) {
    std::error_code error;
    const std::filesystem::file_time_type time = std::filesystem::last_write_time(path, error);
    return error ? std::filesystem::file_time_type {} : time;
}

// RGBA画像のピクセル容量
constexpr UINT64 kRgbaBytesPerPixel = 4;
constexpr size_t kBcBlockSize = 4;
constexpr size_t kAlphaOffset = 3;
constexpr uint8_t kOpaqueAlpha = 255;

}

using namespace Microsoft::WRL;

namespace {

// WIC画像の展開とミップマップ生成
HRESULT LoadWicTexture(const wchar_t* path, DirectX::WIC_FLAGS flags, DirectX::ScratchImage& result) {
    DirectX::ScratchImage image;
    HRESULT hr = DirectX::LoadFromWICFile(path, flags, nullptr, image);
    ENGINE_ASSERT(SUCCEEDED(hr));
    hr = DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::TEX_FILTER_BOX, 0, result);
    if (FAILED(hr)) {
        hr = result.InitializeFromImage(*image.GetImages());
        ENGINE_ASSERT(SUCCEEDED(hr));
    }
    return hr;
}

/**
 * @brief 1辺が上限を超える画像を、縦横比を保って半分ずつ上限以下まで縮めミップマップを作り直す
 * @return 縮めたらtrue（上限なし・上限以下・縮められなかった時はfalseで元の画像を使う）
 */
bool ShrinkTextureForPack(const std::string& filePath, const DirectX::ScratchImage& source, DirectX::ScratchImage& shrunk) {
    const auto& metadata = source.GetMetadata();
    const size_t maxSize = AssetPack::GetInstance()->TextureMaxSize(filePath);
    if (maxSize == 0 || (metadata.width <= maxSize && metadata.height <= maxSize)
        || metadata.IsCubemap() || DirectX::IsCompressed(metadata.format)
        || metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D) {
        return false;
    }
    size_t width = metadata.width;
    size_t height = metadata.height;
    while (width > maxSize || height > maxSize) {
        width = (std::max)(width / 2, size_t { 1 });
        height = (std::max)(height / 2, size_t { 1 });
    }
    DirectX::ScratchImage resized;
    if (FAILED(DirectX::Resize(*source.GetImage(0, 0, 0), width, height, DirectX::TEX_FILTER_DEFAULT, resized))
        || FAILED(DirectX::GenerateMipMaps(resized.GetImages(), resized.GetImageCount(), resized.GetMetadata(),
            DirectX::TEX_FILTER_BOX, 0, shrunk))) {
        Logger::LogWarning("[AssetPack] 画像を縮められなかったため元の大きさで記録します: " + filePath);
        return false;
    }
    return true;
}

/** @brief cook用の画像をRGBA8へ揃え、アルファに応じたBC形式のDDSへ圧縮する */
bool CompressTextureForPack(const std::string& filePath, const DirectX::ScratchImage& original, DirectX::Blob& blob) {
    DirectX::ScratchImage shrunk;
    const DirectX::ScratchImage& source = ShrinkTextureForPack(filePath, original, shrunk) ? shrunk : original;
    const auto& metadata = source.GetMetadata();
    if (!AssetPack::GetInstance()->ShouldCompressTexture(filePath)
        || metadata.IsCubemap() || DirectX::IsCompressed(metadata.format)
        || metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D
        || metadata.width % kBcBlockSize != 0 || metadata.height % kBcBlockSize != 0) {
        return false;
    }

    const bool isSrgb = DirectX::IsSRGB(metadata.format);
    const DXGI_FORMAT rgbaFormat = isSrgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    DirectX::ScratchImage converted;
    const DirectX::ScratchImage* rgba = &source;
    if (metadata.format != rgbaFormat) {
        if (FAILED(DirectX::Convert(source.GetImages(), source.GetImageCount(), metadata,
                rgbaFormat, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, converted))) {
            Logger::LogWarning("[AssetPack] 画像のRGBA8変換に失敗したため元のDDSを記録します: " + filePath);
            return false;
        }
        rgba = &converted;
    }

    // 全ミップ・配列要素の実画素を調べ、行末のパディングは判定しない
    bool opaque = true;
    for (size_t i = 0; i < rgba->GetImageCount() && opaque; ++i) {
        const auto& image = rgba->GetImages()[i];
        for (size_t y = 0; y < image.height && opaque; ++y) {
            const uint8_t* row = image.pixels + y * image.rowPitch;
            for (size_t x = 0; x < image.width; ++x) {
                if (row[x * kRgbaBytesPerPixel + kAlphaOffset] != kOpaqueAlpha) {
                    opaque = false;
                    break;
                }
            }
        }
    }
    const DXGI_FORMAT format = opaque
        ? (isSrgb ? DXGI_FORMAT_BC1_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM)
        : (isSrgb ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM);
    const auto flags = opaque ? DirectX::TEX_COMPRESS_PARALLEL
        : static_cast<DirectX::TEX_COMPRESS_FLAGS>(DirectX::TEX_COMPRESS_BC7_QUICK | DirectX::TEX_COMPRESS_PARALLEL);
    DirectX::ScratchImage compressed;
    if (FAILED(DirectX::Compress(rgba->GetImages(), rgba->GetImageCount(), rgba->GetMetadata(),
            format, flags, DirectX::TEX_THRESHOLD_DEFAULT, compressed))
        || FAILED(DirectX::SaveToDDSMemory(compressed.GetImages(), compressed.GetImageCount(),
            compressed.GetMetadata(), DirectX::DDS_FLAGS_NONE, blob))) {
        Logger::LogWarning("[AssetPack] 画像圧縮に失敗したため未圧縮のDDSを記録します: " + filePath);
        return false;
    }
    return true;
}

/** @brief WICで読める画像ファイルを読み込む */
HRESULT LoadDefaultWicTexture(const wchar_t* path, DirectX::ScratchImage& result) {
    return LoadWicTexture(path, DirectX::WIC_FLAGS_FORCE_SRGB, result);
}

// 拡張子とデコード処理の対応
struct TextureLoader {
    const char* extension;
    HRESULT (*load)(const wchar_t*, DirectX::ScratchImage&);
};
constexpr TextureLoader kTextureLoaders[] = {
    { "dds", [](const wchar_t* path, DirectX::ScratchImage& result) -> HRESULT {
        return DirectX::LoadFromDDSFile(path, DirectX::DDS_FLAGS_NONE, nullptr, result);
    } },
    { "gif", [](const wchar_t* path, DirectX::ScratchImage& result) -> HRESULT {
        return LoadWicTexture(path, DirectX::WIC_FLAGS_DEFAULT_SRGB, result);
    } },
};

}

// ══════════════════════════════════════════════════════
// 初期化とテクスチャデコード
// ══════════════════════════════════════════════════════

/** @brief TextureManagerの唯一のインスタンスを返す */
TextureManager* TextureManager::GetInstance() {
    static TextureManager sInstance;
    return &sInstance;
}

/** @brief マネージャーの初期化 */
void TextureManager::Initialize(DirectXCommon* dxCommon) {
    dxCommon_ = dxCommon;
    textureDatas_.clear();

    ID3D12Device* device = dxCommon_->GetDevice();
    HRESULT hr;

    // コピーキューを作成（グラフィックスキューと独立して動作する）
    D3D12_COMMAND_QUEUE_DESC copyQueueDesc { };
    copyQueueDesc.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    copyQueueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
    copyQueueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    hr = device->CreateCommandQueue(&copyQueueDesc, IID_PPV_ARGS(&copyQueue_));
    ENGINE_ASSERT(SUCCEEDED(hr));

    // コピーキュー用アロケータ・コマンドリストを作成（再利用するため永続化）
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_COPY, IID_PPV_ARGS(&copyAllocator_));
    ENGINE_ASSERT(SUCCEEDED(hr));
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_COPY,
        copyAllocator_.Get(), nullptr, IID_PPV_ARGS(&copyCmdList_));
    ENGINE_ASSERT(SUCCEEDED(hr));
    // LoadTexture()がいつでも記録できるようOpen状態のままにしておく

    // コピーフェンスとイベントを作成（再利用するため永続化）
    hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copyFence_));
    ENGINE_ASSERT(SUCCEEDED(hr));
    copyFenceEvent_ = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    ENGINE_ASSERT(copyFenceEvent_ != nullptr);

    // バリア遷移用（グラフィックスキュー）アロケータ・コマンドリストを作成（再利用するため永続化）
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&transAllocator_));
    ENGINE_ASSERT(SUCCEEDED(hr));
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
        transAllocator_.Get(), nullptr, IID_PPV_ARGS(&transCmdList_));
    ENGINE_ASSERT(SUCCEEDED(hr));
    transCmdList_->Close(); // FlushUploads()でResetして使うため最初は閉じておく
}

namespace {
/** @brief 拡張子に合った読み込み方で画像ファイルを読む */
void LoadTextureFile(const std::wstring& path, const std::string& ext, DirectX::ScratchImage& image) {
    auto loader = &LoadDefaultWicTexture;
    for (const auto& entry : kTextureLoaders) {
        if (ext == entry.extension) {
            loader = entry.load;
            break;
        }
    }
    const HRESULT hr = loader(path.c_str(), image);
    ENGINE_ASSERT(SUCCEEDED(hr));
}

/** @brief 展開とミップマップ生成を終えた画像を、DDSとしてpakへ記録する */
void RecordTextureToPack(const std::string& filePath, const std::string& packKey, const DirectX::ScratchImage& image) {
    // 描画用の画像は変更せず、pak用の非圧縮画像だけRGBA8へ揃える
    DirectX::ScratchImage packImage;
    const DirectX::ScratchImage* packSource = &image;
    const auto& sourceMetadata = image.GetMetadata();
    const DXGI_FORMAT rgbaFormat = DirectX::IsSRGB(sourceMetadata.format)
        ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    if (!DirectX::IsCompressed(sourceMetadata.format) && sourceMetadata.format != rgbaFormat) {
        if (SUCCEEDED(DirectX::Convert(image.GetImages(), image.GetImageCount(), sourceMetadata,
                rgbaFormat, DirectX::TEX_FILTER_DEFAULT, DirectX::TEX_THRESHOLD_DEFAULT, packImage))) {
            packSource = &packImage;
        } else {
            Logger::LogWarning("[AssetPack] 画像のRGBA8変換に失敗したため元のDDSを記録します: " + filePath);
        }
    }
    DirectX::Blob blob;
    if (SUCCEEDED(DirectX::SaveToDDSMemory(packSource->GetImages(), packSource->GetImageCount(),
            packSource->GetMetadata(), DirectX::DDS_FLAGS_NONE, blob))) {
        DirectX::Blob compressedBlob;
        const bool compressed = CompressTextureForPack(filePath, *packSource, compressedBlob)
            && compressedBlob.GetBufferSize() < blob.GetBufferSize();
        const DirectX::Blob& recordedBlob = compressed ? compressedBlob : blob;
        const auto* begin = static_cast<const uint8_t*>(recordedBlob.GetBufferPointer());
        AssetPack::GetInstance()->Record(packKey, std::vector<uint8_t>(begin, begin + recordedBlob.GetBufferSize()),
            compressed ? blob.GetBufferSize() : 0);
    }
}

/** @brief 画像の全サブリソースをアップロードバッファへ書き込む */
void WriteUploadBuffer(ID3D12Resource* uploadBuffer, const DirectX::ScratchImage& image,
    const std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>& footprints, const std::vector<UINT>& numRows, const std::vector<UINT64>& rowSizes) {
    const DirectX::TexMetadata& metadata = image.GetMetadata();
    // BC形式ではnumRowsがブロック行数、rowSizesとrowPitchがブロック行のバイト数になる
    // アップロードバッファをマップして全サブリソースを1行ずつ書き込む
    BYTE* pMappedData = nullptr;
    const HRESULT hr = uploadBuffer->Map(0, nullptr, reinterpret_cast<void**>(&pMappedData));
    ENGINE_ASSERT(SUCCEEDED(hr));

    for (size_t arrayIndex = 0; arrayIndex < metadata.arraySize; ++arrayIndex) {
        for (size_t mipLevel = 0; mipLevel < metadata.mipLevels; ++mipLevel) {
            const UINT subresource = UINT(mipLevel + arrayIndex * metadata.mipLevels);
            const DirectX::Image* img = image.GetImage(mipLevel, arrayIndex, 0);
            const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& fp = footprints[subresource];
            for (UINT row = 0; row < numRows[subresource]; ++row) {
                memcpy(
                    pMappedData + fp.Offset + static_cast<UINT64>(row) * fp.Footprint.RowPitch,
                    img->pixels + static_cast<UINT64>(row) * img->rowPitch,
                    rowSizes[subresource]);
            }
        }
    }

    uploadBuffer->Unmap(0, nullptr);
}

} // namespace

/** @brief 画像ファイルをデコードしGPUリソース／アップロードバッファを作成する（コピーコマンドはまだ記録しない） */
DecodedTexture TextureManager::DecodeTexture(const std::string& filePath) {
    LoadTrace::Scope trace("テクスチャ", filePath);
    ENGINE_ASSERT(dxCommon_);
    ID3D12Device* device = dxCommon_->GetDevice();

    // WIC（PNG/JPG読み込み）はCOMを使うため、ワーカースレッドではここで初期化しておく
    // （既にそのスレッドで初期化済みならS_FALSEが返るだけで害はない、DDSはWICを使わないので不要だが無条件に呼んでおく）
    HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool comInitializedHere = SUCCEEDED(coHr);

    DecodedTexture decoded;

    // 画像ファイルを読み込む
    std::wstring filePathW = StringUtility::ConvertString(filePath);

    const std::string ext = StringUtility::ToLower(filePath.substr(filePath.find_last_of('.') + 1));

    // 最終的な画像データを格納するScratchImage
    DirectX::ScratchImage finalImage { };

    // pakにミップマップ生成済みの変換結果があれば、PNGの展開とミップマップ生成を丸ごと省く
    const std::string packKey = "tex:" + filePath;
    std::vector<uint8_t> packed;
    const bool loadedFromPack = AssetPack::GetInstance()->Read(packKey, packed)
        && SUCCEEDED(DirectX::LoadFromDDSMemory(packed.data(), packed.size(), DirectX::DDS_FLAGS_NONE, nullptr, finalImage));
    if (!loadedFromPack) {
        LoadTextureFile(filePathW, ext, finalImage);
    }

    // cook中は、展開とミップマップ生成を終えた結果をDDSとしてpakへ記録する（元がDDSのキューブマップ等もそのまま入れる）
    if (!loadedFromPack && AssetPack::GetInstance()->IsCooking()) {
        RecordTextureToPack(filePath, packKey, finalImage);
    }

    const DirectX::TexMetadata& metadata = finalImage.GetMetadata();
    decoded.metadata = metadata;
    D3D12_RESOURCE_DESC resourceDesc { };
    resourceDesc.Width = UINT(metadata.width);
    resourceDesc.Height = UINT(metadata.height);
    resourceDesc.MipLevels = UINT16(metadata.mipLevels);
    resourceDesc.DepthOrArraySize = UINT16(metadata.arraySize);
    resourceDesc.Format = metadata.format;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION(metadata.dimension);

    // VRAM（DEFAULT heap）にテクスチャリソースを作成
    // COMMON状態で作成することで、コピーキューがCOPY_DESTへ自動昇格して
    // ExecuteCommandLists後にCOMMONへ自動復帰する（implicit promotion / decay）
    auto resource = pipelineHelper::CreateDefaultResource(device, resourceDesc, D3D12_RESOURCE_STATE_COMMON);

    // GetCopyableFootprintsでサブリソースごとのレイアウトと合計サイズを取得
    const UINT subresourceCount = UINT(metadata.mipLevels * metadata.arraySize);
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(subresourceCount);
    std::vector<UINT> numRows(subresourceCount);
    std::vector<UINT64> rowSizes(subresourceCount);
    UINT64 totalSize = 0;
    device->GetCopyableFootprints(&resourceDesc, 0, subresourceCount, 0,
        footprints.data(), numRows.data(), rowSizes.data(), &totalSize);

    // 全サブリソースぶんの大きさのアップロードバッファ
    ComPtr<ID3D12Resource> uploadBuffer = pipelineHelper::CreateUploadBuffer(device, totalSize);

    WriteUploadBuffer(uploadBuffer.Get(), finalImage, footprints, numRows, rowSizes);

    if (comInitializedHere) {
        CoUninitialize();
    }

    decoded.resource = resource;
    decoded.uploadBuffer = uploadBuffer;
    decoded.footprints = std::move(footprints);
    decoded.subresourceCount = subresourceCount;
    return decoded;
}

// ══════════════════════════════════════════════════════
// GPUアップロード
// ══════════════════════════════════════════════════════

/** @brief デコード結果の転送コマンドを記録してまとめて実行するまで保留する */
void TextureManager::QueueUpload(const DecodedTexture& decoded) {
    // 永続コピーコマンドリストにサブリソースごとの転送コマンドを記録する
    // （実行はFlushUploads()で一括して行う）
    for (UINT subresource = 0; subresource < decoded.subresourceCount; ++subresource) {
        D3D12_TEXTURE_COPY_LOCATION dst { };
        dst.pResource = decoded.resource.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dst.SubresourceIndex = subresource;

        D3D12_TEXTURE_COPY_LOCATION src { };
        src.pResource = decoded.uploadBuffer.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint = decoded.footprints[subresource];

        copyCmdList_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }

    // GPU完了までuploadBufferとresourceを保持する（FlushUploads()で解放）
    pendingUploadBuffers_.push_back(decoded.uploadBuffer);
    pendingResources_.push_back(decoded.resource);
    hasPendingCopies_ = true;
}

/** @brief 画像ファイルを読み込み、GPUリソースを作成してコピーコマンドを積む（SRVはまだ作らない） */
ComPtr<ID3D12Resource> TextureManager::LoadAndQueueUpload(
    const std::string& filePath, DirectX::TexMetadata& outMetadata) {
    DecodedTexture decoded = DecodeTexture(filePath);
    outMetadata = decoded.metadata;
    ComPtr<ID3D12Resource> resource = decoded.resource;
    QueueUpload(decoded);
    return resource;
}

/** @brief 欠落パスを識別できる市松模様を同じキーで登録する */
void TextureManager::LoadMissingTexture(const std::string& filePath) {
    constexpr uint32_t kFallbackSide = 2;
    static constexpr uint8_t kMissingTexture[] = {
        255, 0, 255, 255, 32, 32, 32, 255,
        32, 32, 32, 255, 255, 0, 255, 255,
    };
    Logger::LogWarning("Texture not found. Using fallback: " + filePath);
    LoadFromRawRGBA8(filePath, kMissingTexture, kFallbackSide, kFallbackSide);
}

/** @brief 複数のテクスチャをまとめて読み込む */
void TextureManager::LoadTexturesParallel(const std::vector<std::string>& filePaths) {
    // 読み込み済みは飛ばしてファイルもpakにも無いものは警告用のテクスチャで代用する
    std::vector<std::string> toLoad;
    toLoad.reserve(filePaths.size());
    for (auto& path : filePaths) {
        if (textureDatas_.contains(path)) {
            continue;
        }
        if (!std::filesystem::exists(path) && !AssetPack::GetInstance()->Contains("tex:" + path)) {
            // 欠落パス名のまま登録して、呼び出し側を変更せず警告表示へ差し替える
            LoadMissingTexture(path);
        } else {
            toLoad.push_back(path);
        }
    }
    if (toLoad.empty()) {
        return;
    }

    // デコード＋ミップ生成（GPUコマンドリストに触れない部分）だけをワーカースレッドで並列に行う
    // ID3D12Deviceのメソッドはフリースレッドなので、CreateCommittedResource等をここで呼んでも安全
    std::vector<std::future<DecodedTexture>> futures;
    futures.reserve(toLoad.size());
    for (auto& path : toLoad) {
        futures.push_back(std::async(std::launch::async, [this, path] {
            return DecodeTexture(path);
        }));
    }

    // コピーコマンドの記録・SRV確保は共有状態（copyCmdList_ / SrvManager）を触るため呼び出しスレッドで順番に行う
    for (size_t i = 0; i < toLoad.size(); ++i) {
        DecodedTexture decoded = futures[i].get();
        DirectX::TexMetadata metadata = decoded.metadata;
        QueueUpload(decoded);

        uint32_t srvIndex = SrvManager::GetInstance()->Allocate();
        if (metadata.IsCubemap()) {
            SrvManager::GetInstance()->CreateSrvForTextureCube(
                srvIndex, decoded.resource.Get(), metadata.format, UINT(metadata.mipLevels));
        } else {
            SrvManager::GetInstance()->CreateSrvForTexture2D(
                srvIndex, decoded.resource.Get(), metadata.format, UINT(metadata.mipLevels));
        }

        TextureData& data = textureDatas_[toLoad[i]];
        data.resource = decoded.resource;
        data.srvIndex = srvIndex;
        data.metadata = metadata;
        data.lastWriteTime = LastWriteTimeOrEmpty(toLoad[i]);
    }
}

/** @brief 画像ファイルを読み込みGPUリソースを作成する */
void TextureManager::LoadTexture(const std::string& filePath) {
    // 読み込み済みなら早期リターン
    if (textureDatas_.contains(filePath)) {
        return;
    }

    if (!std::filesystem::exists(filePath) && !AssetPack::GetInstance()->Contains("tex:" + filePath)) {
        // ピンクと黒の市松模様にして、欠落箇所を実行画面から特定できるようにする
        LoadMissingTexture(filePath);
        return;
    }

    DirectX::TexMetadata metadata;
    ComPtr<ID3D12Resource> resource = LoadAndQueueUpload(filePath, metadata);

    // SRV作成はCPUのみの操作なのでGPU完了前でも安全
    uint32_t srvIndex = SrvManager::GetInstance()->Allocate();

    if (metadata.IsCubemap()) {
        SrvManager::GetInstance()->CreateSrvForTextureCube(
            srvIndex, resource.Get(), metadata.format, UINT(metadata.mipLevels));
    } else {
        SrvManager::GetInstance()->CreateSrvForTexture2D(
            srvIndex, resource.Get(), metadata.format, UINT(metadata.mipLevels));
    }

    // データ保存
    TextureData& data = textureDatas_[filePath];
    data.resource = resource;
    data.srvIndex = srvIndex; // インデックスを保存
    data.metadata = metadata;
    data.lastWriteTime = LastWriteTimeOrEmpty(filePath);
}

// ══════════════════════════════════════════════════════
// テクスチャ参照
// ══════════════════════════════════════════════════════

/** @brief 読み込み済みテクスチャのSRVインデックスを返す */
uint32_t TextureManager::GetTextureIndexByFilePath(const std::string& filePath) {
    ENGINE_ASSERT(textureDatas_.contains(filePath));
    return textureDatas_[filePath].srvIndex;
}

/** @brief 指定したテクスチャのGPUハンドルを取得する */
D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(const std::string& filePath) {
    ENGINE_ASSERT(textureDatas_.contains(filePath));
    // 描画を複数のスレッドで記録する時にも呼ばれるので、表を書き換えない引き方（at）にする
    return SrvManager::GetInstance()->GetGPUDescriptorHandle(textureDatas_.at(filePath).srvIndex);
}

/** @brief 指定したテクスチャのメタデータ（幅、高さ、形式など）を取得する */
const DirectX::TexMetadata& TextureManager::GetMetaData(const std::string& filePath) {
    ENGINE_ASSERT(textureDatas_.contains(filePath));
    return textureDatas_[filePath].metadata;
}

// ══════════════════════════════════════════════════════
// アップロード確定と再読み込み
// ══════════════════════════════════════════════════════

/** @brief 保留中のテクスチャ転送を一括実行してGPUとの同期を1回だけ行う */
void TextureManager::FlushUploads() {
    if (!hasPendingCopies_) {
        return;
    }
    hasPendingCopies_ = false;

    HRESULT hr;

    // 1. コピーコマンドリストを閉じてコピーキューで一括実行

    hr = copyCmdList_->Close();
    ENGINE_ASSERT(SUCCEEDED(hr));
    ID3D12CommandList* copyCmds[] = { copyCmdList_.Get() };
    copyQueue_->ExecuteCommandLists(1, copyCmds);

    // 2. コピーキュー完了を待機（全テクスチャを通じて1回のみ）

    DirectXCommon::WaitForFence(copyQueue_.Get(), copyFence_.Get(), copyFenceValue_, copyFenceEvent_);
    // コピー完了後にアップロードバッファを解放する
    pendingUploadBuffers_.clear();

    // 3. COMMON → PIXEL_SHADER_RESOURCEバリアをグラフィックスキューで一括処理
    //    （コピーキューのExecuteCommandLists後、リソースはCOMMON状態に復帰している）

    hr = transAllocator_->Reset();
    ENGINE_ASSERT(SUCCEEDED(hr));
    hr = transCmdList_->Reset(transAllocator_.Get(), nullptr);
    ENGINE_ASSERT(SUCCEEDED(hr));

    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    barriers.reserve(pendingResources_.size());
    for (auto& res : pendingResources_) {
        barriers.push_back(DirectXCommon::MakeTransitionBarrier(
            res.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE));
    }
    if (!barriers.empty()) {
        transCmdList_->ResourceBarrier(UINT(barriers.size()), barriers.data());
    }
    hr = transCmdList_->Close();
    ENGINE_ASSERT(SUCCEEDED(hr));
    ID3D12CommandList* transCmds[] = { transCmdList_.Get() };
    dxCommon_->GetCommandQueue()->ExecuteCommandLists(1, transCmds);

    // グラフィックスキューの完了待機（DirectXCommonの永続フェンスを再利用）
    dxCommon_->WaitForGpu();
    pendingResources_.clear();

    // 4. コピーアロケータとコマンドリストをリセットして次のバッチに備える

    hr = copyAllocator_->Reset();
    ENGINE_ASSERT(SUCCEEDED(hr));
    hr = copyCmdList_->Reset(copyAllocator_.Get(), nullptr);
    ENGINE_ASSERT(SUCCEEDED(hr));
}

/** @brief 読み込み済みテクスチャのファイル更新日時をチェックして変更があれば再読み込みする */
void TextureManager::CheckHotReload() {
    if (!hotReloadEnabled_) {
        return;
    }
    /** @brief 再読み込みしたテクスチャと差し替えに使う管理情報 */
    struct Reloaded {
        std::string path;
        ComPtr<ID3D12Resource> resource;
        DirectX::TexMetadata metadata;
    };
    std::vector<Reloaded> reloaded;

    for (auto& [path, data] : textureDatas_) {
        // LoadFromRawRGBA8生成のテクスチャ（ファイルを持たない）は対象外
        if (data.lastWriteTime == std::filesystem::file_time_type { }) {
            continue;
        }
        // ファイルが一時的に開けない時は空の日時になるので次のフレームにもう一度調べる
        const std::filesystem::file_time_type writeTime = LastWriteTimeOrEmpty(path);
        if (writeTime <= data.lastWriteTime) {
            continue;
        }
        data.lastWriteTime = writeTime;
        DirectX::TexMetadata metadata;
        ComPtr<ID3D12Resource> resource = LoadAndQueueUpload(path, metadata);
        reloaded.push_back({ path, resource, metadata });
    }
    if (reloaded.empty()) {
        return;
    }
    // 新しいリソースへのコピーとバリア遷移をまとめて完了させる
    // （開発中のアセット反復用途なので、同期待ちのコストは許容する）
    FlushUploads();
    for (auto& r : reloaded) {
        TextureData& data = textureDatas_[r.path];
        if (r.metadata.IsCubemap()) {
            SrvManager::GetInstance()->CreateSrvForTextureCube(
                data.srvIndex, r.resource.Get(), r.metadata.format, UINT(r.metadata.mipLevels));
        } else {
            SrvManager::GetInstance()->CreateSrvForTexture2D(
                data.srvIndex, r.resource.Get(), r.metadata.format, UINT(r.metadata.mipLevels));
        }
        data.resource = r.resource;
        data.metadata = r.metadata;
        Logger::LogInfo("[TextureManager] Reloaded: " + r.path);
    }
}
// ══════════════════════════════════════════════════════
// メモリデータ読み込みと終了処理
// ══════════════════════════════════════════════════════
void TextureManager::LoadFromRawRGBA8(const std::string& name,
    const uint8_t* rgbaData, uint32_t width, uint32_t height) {
    if (textureDatas_.contains(name)) {
        return;
    }
    // RGBAの画素データから、ミップ1段のテクスチャを作る
    ID3D12Device* device = dxCommon_->GetDevice();
    HRESULT hr;
    // テクスチャリソース（DEFAULT heap）
    D3D12_RESOURCE_DESC resourceDesc { };
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Width = width;
    resourceDesc.Height = height;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = 1;
    resourceDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    resourceDesc.SampleDesc.Count = 1;
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    auto resource = pipelineHelper::CreateDefaultResource(device, resourceDesc, D3D12_RESOURCE_STATE_COMMON);
    // アップロードバッファ（行ピッチアライメントを考慮）
    // アップロードバッファは行ごとに決まった境界へ揃えるので、その幅で確保して1行ずつ書く
    const UINT64 rowPitch = ((static_cast<UINT64>(width) * kRgbaBytesPerPixel + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) / D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) * D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    const UINT64 uploadSize = rowPitch * height;
    ComPtr<ID3D12Resource> uploadBuffer = pipelineHelper::CreateUploadBuffer(device, uploadSize);
    // ピクセルデータを行ごとにコピー（RowPitchのパディングに対応）
    BYTE* pMapped = nullptr;
    hr = uploadBuffer->Map(0, nullptr, reinterpret_cast<void**>(&pMapped));
    ENGINE_ASSERT(SUCCEEDED(hr));
    for (uint32_t row = 0; row < height; ++row) {
        memcpy(pMapped + row * rowPitch,
            rgbaData + static_cast<UINT64>(row) * width * kRgbaBytesPerPixel,
            static_cast<size_t>(width) * kRgbaBytesPerPixel);
    }
    uploadBuffer->Unmap(0, nullptr);
    // コピーコマンドを積む
    // アップロードバッファからテクスチャへのコピーを積み、転送が終わるまでバッファを持っておく
    D3D12_TEXTURE_COPY_LOCATION dst { };
    dst.pResource = resource.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION src { };
    src.pResource = uploadBuffer.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = width;
    src.PlacedFootprint.Footprint.Height = height;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(rowPitch);
    copyCmdList_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    pendingUploadBuffers_.push_back(uploadBuffer);
    pendingResources_.push_back(resource);
    hasPendingCopies_ = true;
    // SRV作成
    uint32_t srvIndex = SrvManager::GetInstance()->Allocate();
    SrvManager::GetInstance()->CreateSrvForTexture2D(
        srvIndex, resource.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, 1);
    // 名前で引けるようテクスチャ情報を登録する
    TextureData& data = textureDatas_[name];
    data.resource = resource;
    data.srvIndex = srvIndex;
    data.metadata = { };
    data.metadata.width = width;
    data.metadata.height = height;
    data.metadata.depth = 1;
    data.metadata.arraySize = 1;
    data.metadata.mipLevels = 1;
    data.metadata.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    data.metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;
}
/** @brief マネージャーの終了処理保持している全テクスチャリソースを解放する */
void TextureManager::Finalize() {
    // 保留中の転送があれば完了させてからリソースを解放する
    FlushUploads();
    if (copyFenceEvent_) {
        CloseHandle(copyFenceEvent_);
        copyFenceEvent_ = nullptr;
    }
    textureDatas_.clear();
}
} // namespace engine::graphics
