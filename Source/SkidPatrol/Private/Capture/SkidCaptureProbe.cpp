// Skid Patrol 2219

#include "Capture/SkidCaptureProbe.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"

namespace SkidCapture
{
	FString ProbeJson(const FString& EngineVersion)
	{
		return FString::Printf(TEXT("{\"hook\":\"skid-capture\",\"schema\":%d,\"engine_version\":\"%s\"}\n"), ProbeSchema, *EngineVersion);
	}

	bool WriteProbe(const FString& Path, FString& OutError)
	{
		if (Path.IsEmpty())
		{
			OutError = TEXT("probe path is empty");
			return false;
		}

		const FString Dir = FPaths::GetPath(Path);
		if (!Dir.IsEmpty())
		{
			IFileManager::Get().MakeDirectory(*Dir, true);
		}

		const FString Json = ProbeJson(FEngineVersion::Current().ToString());
		if (!FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutError = FString::Printf(TEXT("could not write probe file %s"), *Path);
			return false;
		}
		return true;
	}
}
