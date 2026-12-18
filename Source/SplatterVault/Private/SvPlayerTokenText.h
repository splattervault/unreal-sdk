// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"

/**
 * What the player-token verifier needs to read text exactly as the Node SDK does (JavaScript semantics): Node's
 * base64url decoder, JSON.parse's grammar and numbers, String.prototype.trim and Number(string), and the character
 * classes of Node's regular expressions written out. Ports of Unity's PlayerTokenText.
 */
namespace SvTokenText
{
	/** Number.MAX_SAFE_INTEGER. */
	constexpr double MaxSafeInteger = 9007199254740991.0;

	bool IsBase64Url(const FString& S);
	bool IsKid(const FString& S);
	bool IsLowerUuid(const FString& S);
	bool IsJti(const FString& S);
	bool IsAppId(const FString& S);
	bool IsSignInMethod(const FString& S);
	/** /^(org|game):([1-9][0-9]{0,9})$/ */
	bool TryParseScope(const FString& S, FString& OutKind, int64& OutId);

	/** Node's Buffer.from(s, "base64url") for a string already checked with IsBase64Url. */
	TArray<uint8> Base64UrlDecode(const FString& S);
	/** base64url without padding. */
	FString Base64UrlEncode(const TArray<uint8>& Bytes);

	/**
	 * UTF-8 to UTF-16 code units, every bad sequence one U+FFFD (the WHATWG decoder, as Node's Buffer.toString). Code
	 * units, not an FString: a NUL byte is data here and an FString would drop it.
	 */
	TArray<TCHAR> Utf8DecodeChars(const uint8* Bytes, int32 Count);
	/** The same as text (for input without NUL). */
	FString Utf8Decode(const uint8* Bytes, int32 Count);

	/** String.prototype.trim. */
	FString JsTrim(const FString& S);
	/** Number(string); NaN for anything else. */
	double JsStringToNumber(const FString& S);
	/** Number.isSafeInteger. */
	bool IsSafeInteger(double D);
}

/**
 * JSON.parse's grammar exactly (ECMA-404): no comments, single quotes, NaN, leading zeros, trailing commas, trailing
 * text or byte order mark; whitespace is space, tab, CR and LF only; a repeated name keeps its last value; any nesting
 * depth (no recursion). Every number is a double. Nodes are addressed by index.
 */
class FSvTokenJson
{
public:
	enum class EType : uint8
	{
		None,
		Null,
		Bool,
		Number,
		String,
		Array,
		Object
	};

	static constexpr int32 NoNode = -1;

	/** False when Text is not one JSON value. */
	bool Parse(const FString& InText);
	/** The same for code units (a NUL among them is an error, as in JSON.parse, outside a string and inside it). */
	bool Parse(const TArray<TCHAR>& InChars);

	int32 Root() const { return RootNode; }
	EType Type(int32 Node) const { return Nodes.IsValidIndex(Node) ? Nodes[Node].Type : EType::None; }
	/** The member Name of an object (case-sensitive), or NoNode. */
	int32 Member(int32 Object, const FString& Name) const;
	bool Has(int32 Object, const FString& Name) const { return Member(Object, Name) != NoNode; }
	const TArray<int32>& Elements(int32 Array) const;
	/** typeof === "string". */
	bool IsString(int32 Node, FString& Out) const;
	bool IsStringEqual(int32 Node, const TCHAR* Value) const;
	/** typeof === "number". */
	bool GetNumber(int32 Node, double& Out) const;
	bool IsBool(int32 Node, bool& Out) const;
	/** A whole number from 1 to 2^31 - 1. */
	bool IsPositiveInt32(int32 Node, int32& Out) const;

private:
	struct FNode
	{
		EType Type = EType::None;
		bool bValue = false;
		double Number = 0;
		FString Str;
		TArray<TPair<FString, int32>> Members;
		TArray<int32> Items;
	};

	bool ParseValue(int32& Out);
	bool ParseName(FString& Out);
	bool ParseScalar(int32& Out);
	bool ParseString(FString& Out);
	bool ParseNumber(int32& Out);
	bool Literal(const TCHAR* Word);
	void SkipWhitespace();
	TCHAR Peek() const { return Pos < Len ? Chars[Pos] : TEXT('\0'); }
	int32 NewNode(EType InType);

	TArray<TCHAR> Chars;
	int32 Pos = 0;
	int32 Len = 0;
	int32 RootNode = NoNode;
	TArray<FNode> Nodes;
};
