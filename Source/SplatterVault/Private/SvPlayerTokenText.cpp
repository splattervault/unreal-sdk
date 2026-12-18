// Copyright (c) SplatterVault. Licensed under the MIT License.

#include "SvPlayerTokenText.h"

#include <limits>

namespace
{
	bool IsB64Char(TCHAR C)
	{
		return (C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '-' || C == '_';
	}

	bool IsLowerHex(TCHAR C)
	{
		return (C >= '0' && C <= '9') || (C >= 'a' && C <= 'f');
	}

	bool IsDigit(TCHAR C)
	{
		return C >= '0' && C <= '9';
	}

	void AppendCodePoint(TArray<TCHAR>& Out, uint32 Cp)
	{
		if (Cp >= 0x10000)
		{
			Cp -= 0x10000;
			Out.Add(TCHAR(0xD800 + (Cp >> 10)));
			Out.Add(TCHAR(0xDC00 + (Cp & 0x3FF)));
		}
		else
		{
			Out.Add(TCHAR(Cp));
		}
	}

	/** JavaScript's WhiteSpace and LineTerminator characters. */
	bool IsJsWhitespace(TCHAR C)
	{
		switch (uint32(C))
		{
			case 0x0009: case 0x000A: case 0x000B: case 0x000C: case 0x000D: case 0x0020: case 0x00A0: case 0x1680:
			case 0x2000: case 0x2001: case 0x2002: case 0x2003: case 0x2004: case 0x2005: case 0x2006: case 0x2007:
			case 0x2008: case 0x2009: case 0x200A: case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000:
			case 0xFEFF:
				return true;
			default:
				return false;
		}
	}

	/** A decimal literal already checked, as a double (out of range: infinity). */
	double ParseDouble(const FString& Lexeme)
	{
		return FCString::Atod(*Lexeme);
	}
}

namespace SvTokenText
{
	bool IsBase64Url(const FString& S)
	{
		if (S.IsEmpty()) return false;
		for (const TCHAR C : S)
		{
			if (!IsB64Char(C)) return false;
		}
		return true;
	}

	bool IsKid(const FString& S)
	{
		if (S.Len() != 16) return false;
		for (const TCHAR C : S)
		{
			if (!IsLowerHex(C)) return false;
		}
		return true;
	}

	bool IsLowerUuid(const FString& S)
	{
		if (S.Len() != 36) return false;
		for (int32 i = 0; i < 36; ++i)
		{
			const TCHAR C = S[i];
			if (i == 8 || i == 13 || i == 18 || i == 23)
			{
				if (C != '-') return false;
			}
			else if (!IsLowerHex(C))
			{
				return false;
			}
		}
		return true;
	}

	bool IsJti(const FString& S)
	{
		return S.Len() >= 16 && S.Len() <= 64 && IsBase64Url(S);
	}

	bool IsAppId(const FString& S)
	{
		if (S.Len() < 1 || S.Len() > 64) return false;
		for (const TCHAR C : S)
		{
			if (C < 0x21 || C > 0x7e) return false;
		}
		return true;
	}

	bool IsSignInMethod(const FString& S)
	{
		if (S.Len() < 1 || S.Len() > 32) return false;
		if (S[0] < 'a' || S[0] > 'z') return false;
		for (int32 i = 1; i < S.Len(); ++i)
		{
			const TCHAR C = S[i];
			if (!((C >= 'a' && C <= 'z') || IsDigit(C) || C == '_' || C == '-')) return false;
		}
		return true;
	}

	bool TryParseScope(const FString& S, FString& OutKind, int64& OutId)
	{
		OutKind.Reset();
		OutId = 0;
		FString Digits;
		if (S.StartsWith(TEXT("org:"), ESearchCase::CaseSensitive))
		{
			OutKind = TEXT("org");
			Digits = S.Mid(4);
		}
		else if (S.StartsWith(TEXT("game:"), ESearchCase::CaseSensitive))
		{
			OutKind = TEXT("game");
			Digits = S.Mid(5);
		}
		else
		{
			return false;
		}
		if (Digits.Len() < 1 || Digits.Len() > 10 || Digits[0] < '1' || Digits[0] > '9') return false;
		for (const TCHAR C : Digits)
		{
			if (!IsDigit(C)) return false;
			OutId = OutId * 10 + (C - '0');
		}
		return true;
	}

	TArray<uint8> Base64UrlDecode(const FString& S)
	{
		const int32 Rem = S.Len() % 4;
		const int32 Length = S.Len() / 4 * 3 + (Rem == 2 ? 1 : Rem == 3 ? 2 : 0);
		TArray<uint8> Out;
		Out.SetNumZeroed(Length);
		int32 O = 0;
		uint32 Acc = 0;
		int32 Bits = 0;
		for (const TCHAR C : S)
		{
			int32 V;
			if (C >= 'A' && C <= 'Z') V = C - 'A';
			else if (C >= 'a' && C <= 'z') V = C - 'a' + 26;
			else if (C >= '0' && C <= '9') V = C - '0' + 52;
			else if (C == '-') V = 62;
			else if (C == '_') V = 63;
			else return TArray<uint8>();
			Acc = (Acc << 6) | uint32(V);
			Bits += 6;
			if (Bits >= 8)
			{
				Bits -= 8;
				if (O < Length) Out[O++] = uint8(Acc >> Bits);
				Acc &= (1u << Bits) - 1;
			}
		}
		return Out;
	}

	FString Base64UrlEncode(const TArray<uint8>& Bytes)
	{
		static const TCHAR* const Alphabet = TEXT("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
		FString Out;
		int32 i = 0;
		for (; i + 2 < Bytes.Num(); i += 3)
		{
			const uint32 N = (uint32(Bytes[i]) << 16) | (uint32(Bytes[i + 1]) << 8) | Bytes[i + 2];
			Out.AppendChar(Alphabet[(N >> 18) & 63]);
			Out.AppendChar(Alphabet[(N >> 12) & 63]);
			Out.AppendChar(Alphabet[(N >> 6) & 63]);
			Out.AppendChar(Alphabet[N & 63]);
		}
		if (Bytes.Num() - i == 1)
		{
			const uint32 N = uint32(Bytes[i]) << 16;
			Out.AppendChar(Alphabet[(N >> 18) & 63]);
			Out.AppendChar(Alphabet[(N >> 12) & 63]);
		}
		else if (Bytes.Num() - i == 2)
		{
			const uint32 N = (uint32(Bytes[i]) << 16) | (uint32(Bytes[i + 1]) << 8);
			Out.AppendChar(Alphabet[(N >> 18) & 63]);
			Out.AppendChar(Alphabet[(N >> 12) & 63]);
			Out.AppendChar(Alphabet[(N >> 6) & 63]);
		}
		return Out;
	}

	FString Utf8Decode(const uint8* Bytes, int32 Count)
	{
		const TArray<TCHAR> Chars = Utf8DecodeChars(Bytes, Count);
		return Chars.Num() > 0 ? FString(Chars.Num(), Chars.GetData()) : FString();
	}

	TArray<TCHAR> Utf8DecodeChars(const uint8* Bytes, int32 Count)
	{
		TArray<TCHAR> Out;
		Out.Reserve(Count);
		int32 i = 0;
		while (i < Count)
		{
			const uint8 B = Bytes[i];
			if (B < 0x80)
			{
				Out.Add(TCHAR(B));
				++i;
				continue;
			}
			int32 Need = 0;
			uint8 Lower = 0x80, Upper = 0xBF;
			uint32 Cp = 0;
			if (B >= 0xC2 && B <= 0xDF)
			{
				Need = 1;
				Cp = B & 0x1F;
			}
			else if (B >= 0xE0 && B <= 0xEF)
			{
				if (B == 0xE0) Lower = 0xA0;
				if (B == 0xED) Upper = 0x9F;
				Need = 2;
				Cp = B & 0x0F;
			}
			else if (B >= 0xF0 && B <= 0xF4)
			{
				if (B == 0xF0) Lower = 0x90;
				if (B == 0xF4) Upper = 0x8F;
				Need = 3;
				Cp = B & 0x07;
			}
			else
			{
				Out.Add(TCHAR(0xFFFD));
				++i;
				continue;
			}
			++i;
			bool bOk = true;
			for (int32 k = 0; k < Need; ++k)
			{
				if (i >= Count || Bytes[i] < Lower || Bytes[i] > Upper)
				{
					bOk = false;
					break;
				}
				Lower = 0x80;
				Upper = 0xBF;
				Cp = (Cp << 6) | (Bytes[i] & 0x3F);
				++i;
			}
			if (bOk) AppendCodePoint(Out, Cp);
			else Out.Add(TCHAR(0xFFFD));
		}
		return Out;
	}

	FString JsTrim(const FString& S)
	{
		int32 Start = 0;
		int32 End = S.Len();
		while (Start < End && IsJsWhitespace(S[Start])) ++Start;
		while (End > Start && IsJsWhitespace(S[End - 1])) --End;
		return S.Mid(Start, End - Start);
	}

	double JsStringToNumber(const FString& In)
	{
		const FString S = JsTrim(In);
		const double NaN = std::numeric_limits<double>::quiet_NaN();
		const double Inf = std::numeric_limits<double>::infinity();
		if (S.Len() == 0) return 0;
		if (S.Equals(TEXT("Infinity"), ESearchCase::CaseSensitive) || S.Equals(TEXT("+Infinity"), ESearchCase::CaseSensitive)) return Inf;
		if (S.Equals(TEXT("-Infinity"), ESearchCase::CaseSensitive)) return -Inf;
		if (S.Len() >= 2 && S[0] == '0')
		{
			int32 Radix = 0;
			switch (S[1])
			{
				case 'x': case 'X': Radix = 16; break;
				case 'o': case 'O': Radix = 8; break;
				case 'b': case 'B': Radix = 2; break;
				default: break;
			}
			if (Radix != 0)
			{
				if (S.Len() == 2) return NaN;
				double V = 0;
				for (int32 i = 2; i < S.Len(); ++i)
				{
					TCHAR C = S[i];
					if (C >= 'A' && C <= 'Z') C = TCHAR(C - 'A' + 'a');
					int32 D;
					if (C >= '0' && C <= '9') D = C - '0';
					else if (C >= 'a' && C <= 'z') D = C - 'a' + 10;
					else return NaN;
					if (D >= Radix) return NaN;
					V = V * Radix + D;
				}
				return V;
			}
		}
		// [+-]? (digits [. digits?] | . digits) ([eE] [+-]? digits)?
		int32 j = 0;
		if (S[j] == '+' || S[j] == '-') ++j;
		int32 IntDigits = 0;
		while (j < S.Len() && IsDigit(S[j])) { ++j; ++IntDigits; }
		int32 FracDigits = 0;
		if (j < S.Len() && S[j] == '.')
		{
			++j;
			while (j < S.Len() && IsDigit(S[j])) { ++j; ++FracDigits; }
		}
		if (IntDigits + FracDigits == 0) return NaN;
		if (j < S.Len() && (S[j] == 'e' || S[j] == 'E'))
		{
			++j;
			if (j < S.Len() && (S[j] == '+' || S[j] == '-')) ++j;
			int32 ExpDigits = 0;
			while (j < S.Len() && IsDigit(S[j])) { ++j; ++ExpDigits; }
			if (ExpDigits == 0) return NaN;
		}
		if (j != S.Len()) return NaN;
		return ParseDouble(S);
	}

	bool IsSafeInteger(double D)
	{
		return FMath::IsFinite(D) && FMath::FloorToDouble(D) == D && FMath::Abs(D) <= MaxSafeInteger;
	}
}

// ─── JSON ─────────────────────────────────────────────────────────────────────────────────────────────────────────

int32 FSvTokenJson::NewNode(EType InType)
{
	FNode N;
	N.Type = InType;
	return Nodes.Add(MoveTemp(N));
}

void FSvTokenJson::SkipWhitespace()
{
	while (Pos < Len)
	{
		const TCHAR C = Chars[Pos];
		if (C != ' ' && C != '\t' && C != '\n' && C != '\r') return;
		++Pos;
	}
}

bool FSvTokenJson::Literal(const TCHAR* Word)
{
	const int32 N = FCString::Strlen(Word);
	if (Pos + N > Len) return false;
	for (int32 i = 0; i < N; ++i)
	{
		if (Chars[Pos + i] != Word[i]) return false;
	}
	Pos += N;
	return true;
}

bool FSvTokenJson::Parse(const FString& InText)
{
	TArray<TCHAR> Units;
	Units.Append(*InText, InText.Len());
	return Parse(Units);
}

bool FSvTokenJson::Parse(const TArray<TCHAR>& InChars)
{
	Chars = InChars;
	Pos = 0;
	Len = Chars.Num();
	Nodes.Reset();
	RootNode = NoNode;
	int32 Value = NoNode;
	if (!ParseValue(Value)) return false;
	SkipWhitespace();
	if (Pos != Len) return false;
	RootNode = Value;
	return true;
}

bool FSvTokenJson::ParseName(FString& Out)
{
	if (Peek() != '"') return false;
	if (!ParseString(Out)) return false;
	SkipWhitespace();
	if (Pos >= Len || Chars[Pos] != ':') return false;
	++Pos;
	return true;
}

bool FSvTokenJson::ParseValue(int32& Out)
{
	TArray<int32> Containers;
	TArray<FString> Names;
	while (true)
	{
		SkipWhitespace();
		int32 Value = NoNode;
		const TCHAR C = Peek();
		if (C == '{')
		{
			++Pos;
			SkipWhitespace();
			if (Peek() == '}')
			{
				++Pos;
				Value = NewNode(EType::Object);
			}
			else
			{
				Containers.Add(NewNode(EType::Object));
				FString Name;
				if (!ParseName(Name)) return false;
				Names.Add(MoveTemp(Name));
				continue;
			}
		}
		else if (C == '[')
		{
			++Pos;
			SkipWhitespace();
			if (Peek() == ']')
			{
				++Pos;
				Value = NewNode(EType::Array);
			}
			else
			{
				Containers.Add(NewNode(EType::Array));
				continue;
			}
		}
		else if (!ParseScalar(Value))
		{
			return false;
		}

		// Hand the finished value to its container; close containers as their brackets come.
		while (true)
		{
			if (Containers.Num() == 0)
			{
				Out = Value;
				return true;
			}
			const int32 Parent = Containers.Last();
			const bool bObject = Nodes[Parent].Type == EType::Object;
			if (bObject)
			{
				const FString Name = Names.Pop();
				bool bReplaced = false;
				for (TPair<FString, int32>& M : Nodes[Parent].Members)
				{
					if (M.Key.Equals(Name, ESearchCase::CaseSensitive))
					{
						M.Value = Value; // a repeated name keeps its last value
						bReplaced = true;
						break;
					}
				}
				if (!bReplaced) Nodes[Parent].Members.Emplace(Name, Value);
			}
			else
			{
				Nodes[Parent].Items.Add(Value);
			}
			SkipWhitespace();
			const TCHAR Next = Peek();
			if (Pos >= Len) return false;
			++Pos;
			if (Next == ',')
			{
				if (bObject)
				{
					SkipWhitespace();
					FString Name;
					if (!ParseName(Name)) return false;
					Names.Add(MoveTemp(Name));
				}
				break;
			}
			if ((Next == '}' && bObject) || (Next == ']' && !bObject))
			{
				Value = Containers.Pop();
				continue;
			}
			return false;
		}
	}
}

bool FSvTokenJson::ParseScalar(int32& Out)
{
	const TCHAR C = Peek();
	if (C == '"')
	{
		FString S;
		if (!ParseString(S)) return false;
		Out = NewNode(EType::String);
		Nodes[Out].Str = MoveTemp(S);
		return true;
	}
	if (C == '-' || IsDigit(C)) return ParseNumber(Out);
	if (Literal(TEXT("true")))
	{
		Out = NewNode(EType::Bool);
		Nodes[Out].bValue = true;
		return true;
	}
	if (Literal(TEXT("false")))
	{
		Out = NewNode(EType::Bool);
		return true;
	}
	if (Literal(TEXT("null")))
	{
		Out = NewNode(EType::Null);
		return true;
	}
	return false;
}

bool FSvTokenJson::ParseString(FString& Out)
{
	if (Pos >= Len || Chars[Pos] != '"') return false;
	++Pos;
	Out.Reset();
	while (true)
	{
		if (Pos >= Len) return false;
		const TCHAR C = Chars[Pos++];
		if (C == '"') return true;
		if (C < 0x20) return false;
		if (C != '\\')
		{
			Out.AppendChar(C);
			continue;
		}
		if (Pos >= Len) return false;
		const TCHAR E = Chars[Pos++];
		switch (E)
		{
			case '"': Out.AppendChar('"'); break;
			case '\\': Out.AppendChar('\\'); break;
			case '/': Out.AppendChar('/'); break;
			case 'b': Out.AppendChar('\b'); break;
			case 'f': Out.AppendChar('\f'); break;
			case 'n': Out.AppendChar('\n'); break;
			case 'r': Out.AppendChar('\r'); break;
			case 't': Out.AppendChar('\t'); break;
			case 'u':
			{
				if (Pos + 4 > Len) return false;
				uint32 Code = 0;
				for (int32 k = 0; k < 4; ++k)
				{
					const TCHAR H = Chars[Pos++];
					int32 D;
					if (H >= '0' && H <= '9') D = H - '0';
					else if (H >= 'a' && H <= 'f') D = H - 'a' + 10;
					else if (H >= 'A' && H <= 'F') D = H - 'A' + 10;
					else return false;
					Code = Code * 16 + uint32(D);
				}
				// A lone surrogate stays, as in JavaScript. A NUL escape becomes U+FFFF (an FString cannot hold NUL): it is no more
				// valid in any checked claim than NUL is.
				Out.AppendChar(Code == 0 ? TCHAR(0xFFFF) : TCHAR(Code));
				break;
			}
			default:
				return false;
		}
	}
}

bool FSvTokenJson::ParseNumber(int32& Out)
{
	const int32 Start = Pos;
	if (Peek() == '-') ++Pos;
	if (Peek() == '0')
	{
		++Pos;
	}
	else if (Peek() >= '1' && Peek() <= '9')
	{
		while (IsDigit(Peek())) ++Pos;
	}
	else
	{
		return false;
	}
	if (Peek() == '.')
	{
		++Pos;
		if (!IsDigit(Peek())) return false;
		while (IsDigit(Peek())) ++Pos;
	}
	if (Peek() == 'e' || Peek() == 'E')
	{
		++Pos;
		if (Peek() == '+' || Peek() == '-') ++Pos;
		if (!IsDigit(Peek())) return false;
		while (IsDigit(Peek())) ++Pos;
	}
	Out = NewNode(EType::Number);
	Nodes[Out].Number = ParseDouble(FString(Pos - Start, Chars.GetData() + Start));
	return true;
}

int32 FSvTokenJson::Member(int32 Object, const FString& Name) const
{
	if (!Nodes.IsValidIndex(Object) || Nodes[Object].Type != EType::Object) return NoNode;
	for (const TPair<FString, int32>& M : Nodes[Object].Members)
	{
		if (M.Key.Equals(Name, ESearchCase::CaseSensitive)) return M.Value;
	}
	return NoNode;
}

const TArray<int32>& FSvTokenJson::Elements(int32 Array) const
{
	static const TArray<int32> Empty;
	return Nodes.IsValidIndex(Array) && Nodes[Array].Type == EType::Array ? Nodes[Array].Items : Empty;
}

bool FSvTokenJson::IsString(int32 Node, FString& Out) const
{
	if (Type(Node) != EType::String) return false;
	Out = Nodes[Node].Str;
	return true;
}

bool FSvTokenJson::IsStringEqual(int32 Node, const TCHAR* Value) const
{
	return Type(Node) == EType::String && Nodes[Node].Str.Equals(Value, ESearchCase::CaseSensitive);
}

bool FSvTokenJson::GetNumber(int32 Node, double& Out) const
{
	if (Type(Node) != EType::Number) return false;
	Out = Nodes[Node].Number;
	return true;
}

bool FSvTokenJson::IsBool(int32 Node, bool& Out) const
{
	if (Type(Node) != EType::Bool) return false;
	Out = Nodes[Node].bValue;
	return true;
}

bool FSvTokenJson::IsPositiveInt32(int32 Node, int32& Out) const
{
	double D;
	if (!GetNumber(Node, D) || !SvTokenText::IsSafeInteger(D) || D <= 0 || D > 2147483647.0) return false;
	Out = int32(D);
	return true;
}
