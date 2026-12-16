// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "SkidSceneFlow.generated.h"

/** Which scene of a mission is playing. None between scenes. */
enum class ESkidScenePhase : uint8
{
	None,
	Pre,
	Post
};

/** One line of the scene that is playing, copied out of the dialogue table so the panel needs no story types. */
struct SKIDPATROL_API FSkidSceneLine
{
	FName Speaker;
	FText Line;
	FName Mood;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FSkidSceneEnded, ESkidScenePhase /*Phase*/);

/**
 * The scene flow for one mission: the pre-scene, the run, the post-scene. World-free: it holds scene names, the active
 * line index and the session's pre-seen flag. It knows nothing of dialogue text or the world.
 *
 * Every way a scene ends (the last line, a skip, a cancel) goes through EndScene, so OnSceneEnded fires exactly once per
 * scene. A scene with no lines ends in the call that begins it. The game mode owns the flow, feeds it the mission row
 * and holds the run while a scene is active.
 */
UCLASS()
class SKIDPATROL_API USkidSceneFlow : public UObject
{
	GENERATED_BODY()

public:
	/** Scene names from the mission row. A name may be empty: that scene has no lines and ends at once. */
	void SetScenes(FName InPreScene, FName InPostScene);
	FName GetSceneName(ESkidScenePhase Phase) const;

	/**
	 * Starts a scene of LineCount lines. Refused (false, nothing starts) while another scene is active, and for a
	 * pre-scene once one has begun this session: a retry never replays the briefing. A scene with no lines ends inside
	 * this call, so OnSceneEnded has already fired when it returns true.
	 */
	bool BeginScene(ESkidScenePhase Phase, int32 LineCount);

	/** Moves past the current line. Advancing past the last line ends the scene. False when no scene is active. */
	bool Advance();

	/** Ends the active scene now. False when no scene is active. */
	bool Skip();

	/** Ends the active scene for a restart. The same end path as Skip. False when no scene is active. */
	bool Cancel();

	bool IsActive() const { return Phase != ESkidScenePhase::None; }
	ESkidScenePhase GetPhase() const { return Phase; }
	int32 GetLineIndex() const { return LineIndex; }
	int32 GetLineCount() const { return LineCount; }

	/** True once a pre-scene has begun in this session. Set when it begins, so a skipped or abandoned briefing counts too. */
	bool HasSeenPre() const { return bPreSeenThisSession; }

	/** Fires once per scene, from the single end path, after the flow has already gone inactive. */
	FSkidSceneEnded OnSceneEnded;

private:
	void EndScene();

	FName PreScene;
	FName PostScene;
	ESkidScenePhase Phase = ESkidScenePhase::None;
	int32 LineIndex = 0;
	int32 LineCount = 0;
	bool bPreSeenThisSession = false;
};
