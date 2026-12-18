// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonValue.h"

/**
 * A JSON document read without Unreal's JSON DOM, whose objects compare keys without case (FJsonObject keeps one of
 * "score" and "Score"). Here object keys stay case-sensitive and every value keeps its exact text: player data keys
 * and values come through as the API sent them.
 */
class SPLATTERVAULT_API FSvRawJson
{
public:
	static constexpr int32 None = -1;

	/** Reads Text (one JSON value, at most 64 levels deep). False when it is not JSON. */
	bool Parse(const FString& InText);

	/** The top value, or None. */
	int32 Root() const { return Nodes.Num() > 0 ? 0 : None; }

	/** The node's type (EJson::None for None). */
	EJson Type(int32 Node) const;

	/** The node's exact text. */
	FString Raw(int32 Node) const;

	/** The member Key of an object (case-sensitive), or None. */
	int32 Member(int32 Object, const FString& Key) const;

	/** An object's members in order (empty for anything else). */
	const TArray<TPair<FString, int32>>& Members(int32 Object) const;

	/** An array's elements in order (empty for anything else). */
	const TArray<int32>& Elements(int32 Array) const;

	/** A string node's decoded value (empty for anything else). */
	FString String(int32 Node) const;

	/** A number node's value. */
	bool Number(int32 Node, double& Out) const;

	/** A whole number within +-2^53. */
	bool Int64(int32 Node, int64& Out) const;

private:
	struct FNode
	{
		EJson Type = EJson::None;
		int32 Start = 0;
		int32 End = 0;
		FString Str;
		TArray<TPair<FString, int32>> Members;
		TArray<int32> Elements;
	};

	bool ParseValue(int32& Pos, int32 Depth, int32& OutNode);
	bool ParseString(int32& Pos, FString& Out) const;
	void SkipSpace(int32& Pos) const;

	FString Text;
	TArray<FNode> Nodes;
};
