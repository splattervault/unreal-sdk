// Copyright (c) SplatterVault. Licensed under the MIT License.

#if SV_SERVER_ENGINE_SUPPORTED
#include "SvServerJson.h"

namespace
{
	/** The number a JSON string holds ("42", "-1.5"), as its own JSON node: false for anything else. */
	bool NumberText(const FString& Text, FSvRawJson& Out)
	{
		return Out.Parse(Text.TrimStartAndEnd()) && Out.Type(Out.Root()) == EJson::Number;
	}

	/** Json.NET's integer parse (NumberStyles.Integer): an optional minus and digits only ("1e3" and "1.0" are not integers). */
	bool IsIntegerText(const FString& Text)
	{
		const FString T = Text.TrimStartAndEnd();
		int32 I = T.StartsWith(TEXT("-")) ? 1 : 0;
		if (I >= T.Len()) return false;
		for (; I < T.Len(); ++I)
		{
			if (T[I] < TEXT('0') || T[I] > TEXT('9')) return false;
		}
		return true;
	}
}

namespace SvServerJson
{
	bool ReadInt64(const FSvRawJson& R, int32 Node, int64& Out)
	{
		if (R.Type(Node) == EJson::String)
		{
			// Json.NET reads a whole-number string into an integer field.
			// Leading zeros ("007") are fine for Json.NET but not JSON: drop them before reading the number.
			const FString Raw = R.String(Node).TrimStartAndEnd();
			if (!IsIntegerText(Raw)) return false;
			const bool bMinus = Raw.StartsWith(TEXT("-"));
			FString Digits = Raw.Mid(bMinus ? 1 : 0);
			while (Digits.Len() > 1 && Digits[0] == TEXT('0')) Digits.RightChopInline(1);
			FSvRawJson Text;
			return NumberText((bMinus ? TEXT("-") : TEXT("")) + Digits, Text) && ReadInt64(Text, Text.Root(), Out);
		}
		// FSvRawJson::Int64 is the one rule for the range (+-(2^53 - 1)); a fraction stays refused.
		int64 V = 0;
		double D = 0;
		if (!R.Int64(Node, V) || !R.Number(Node, D) || D != (double)V) return false;
		Out = V;
		return true;
	}

	bool ReadDouble(const FSvRawJson& R, int32 Node, double& Out)
	{
		if (R.Type(Node) == EJson::String)
		{
			FSvRawJson Text;
			return NumberText(R.String(Node), Text) && Text.Number(Text.Root(), Out);
		}
		return R.Number(Node, Out);
	}

	bool ReadString(const FSvRawJson& R, int32 Node, FString& Out)
	{
		switch (R.Type(Node))
		{
		case EJson::String: Out = R.String(Node); return true;
		// Json.NET writes a number or bool read into a string field as its JSON text.
		case EJson::Number:
		case EJson::Boolean: Out = R.Raw(Node); return true;
		default: return false;
		}
	}

	bool ReadBool(const FSvRawJson& R, int32 Node, bool& Out)
	{
		if (R.Type(Node) == EJson::Boolean)
		{
			Out = R.Raw(Node) == TEXT("true");
			return true;
		}
		if (R.Type(Node) == EJson::String)
		{
			// Json.NET (bool.Parse): "true" / "false", any letter case.
			const FString Text = R.String(Node).TrimStartAndEnd();
			if (Text.Equals(TEXT("true"), ESearchCase::IgnoreCase)) { Out = true; return true; }
			if (Text.Equals(TEXT("false"), ESearchCase::IgnoreCase)) { Out = false; return true; }
		}
		return false;
	}

	bool IsJsonValue(const FString& Text)
	{
		FSvRawJson R;
		return R.Parse(Text.TrimStartAndEnd());
	}

	FString FirstBadRawValue(const TMap<FString, FString>& Values)
	{
		for (const TPair<FString, FString>& V : Values)
		{
			if (!IsJsonValue(V.Value)) return V.Key.IsEmpty() ? FString(TEXT("(empty key)")) : V.Key;
		}
		return FString();
	}

	// ─── FObjectReader ──────────────────────────────────────────────────────────────────────────────────────────────

	int32 FObjectReader::Field(const TCHAR* Name) const
	{
		const int32 F = R.Member(Node, Name);
		return F == FSvRawJson::None || R.Type(F) == EJson::Null ? FSvRawJson::None : F;
	}

	int32 FObjectReader::Typed(const TCHAR* Name, EJson Want)
	{
		const int32 F = Field(Name);
		if (F == FSvRawJson::None) return FSvRawJson::None;
		if (R.Type(F) != Want)
		{
			bOk = false;
			return FSvRawJson::None;
		}
		return F;
	}

	void FObjectReader::String(const TCHAR* Name, FString& Out)
	{
		Out.Reset();
		const int32 F = Field(Name);
		if (F != FSvRawJson::None && !ReadString(R, F, Out))
		{
			Out.Reset();
			bOk = false;
		}
	}

	void FObjectReader::Bool(const TCHAR* Name, bool& Out)
	{
		bool bHas = false;
		Bool(Name, bHas, Out);
	}

	void FObjectReader::Bool(const TCHAR* Name, bool& OutHas, bool& Out)
	{
		OutHas = false;
		Out = false;
		const int32 F = Field(Name);
		if (F == FSvRawJson::None) return;
		if (!ReadBool(R, F, Out))
		{
			Out = false;
			bOk = false;
			return;
		}
		OutHas = true;
	}

	void FObjectReader::Int64(const TCHAR* Name, int64& Out)
	{
		bool bHas = false;
		Int64(Name, bHas, Out);
	}

	void FObjectReader::Int64(const TCHAR* Name, bool& OutHas, int64& Out)
	{
		OutHas = false;
		Out = 0;
		const int32 F = Field(Name);
		if (F == FSvRawJson::None) return;
		if (!ReadInt64(R, F, Out))
		{
			Out = 0;
			bOk = false;
			return;
		}
		OutHas = true;
	}

	void FObjectReader::Int32(const TCHAR* Name, int32& Out)
	{
		bool bHas = false;
		Int32(Name, bHas, Out);
	}

	void FObjectReader::Int32(const TCHAR* Name, bool& OutHas, int32& Out)
	{
		OutHas = false;
		Out = 0;
		int64 Wide = 0;
		bool bHasWide = false;
		Int64(Name, bHasWide, Wide);
		if (!bHasWide) return;
		if (Wide > MAX_int32 || Wide < MIN_int32)
		{
			bOk = false;
			return;
		}
		OutHas = true;
		Out = (int32)Wide;
	}

	void FObjectReader::Double(const TCHAR* Name, double& Out)
	{
		bool bHas = false;
		Double(Name, bHas, Out);
	}

	void FObjectReader::Double(const TCHAR* Name, bool& OutHas, double& Out)
	{
		OutHas = false;
		Out = 0;
		const int32 F = Field(Name);
		if (F == FSvRawJson::None) return;
		if (!ReadDouble(R, F, Out))
		{
			Out = 0;
			bOk = false;
			return;
		}
		OutHas = true;
	}

	void FObjectReader::RawJson(const TCHAR* Name, FString& OutJson)
	{
		OutJson.Reset();
		const int32 F = Field(Name);
		if (F != FSvRawJson::None) OutJson = R.Raw(F);
	}

	void FObjectReader::StringArray(const TCHAR* Name, TArray<FString>& Out)
	{
		Out.Reset();
		const int32 F = Typed(Name, EJson::Array);
		if (F == FSvRawJson::None) return;
		for (const int32 E : R.Elements(F))
		{
			FString V;
			if (!ReadString(R, E, V))
			{
				Out.Reset();
				bOk = false;
				return;
			}
			Out.Add(V);
		}
	}

	void FObjectReader::Int64Array(const TCHAR* Name, TArray<int64>& Out)
	{
		Out.Reset();
		const int32 F = Typed(Name, EJson::Array);
		if (F == FSvRawJson::None) return;
		for (const int32 E : R.Elements(F))
		{
			int64 V = 0;
			if (!ReadInt64(R, E, V))
			{
				Out.Reset();
				bOk = false;
				return;
			}
			Out.Add(V);
		}
	}

	// ─── FObjectWriter ──────────────────────────────────────────────────────────────────────────────────────────────

	FObjectWriter::FObjectWriter()
		: W(TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text))
	{
		W->WriteObjectStart();
	}

	void FObjectWriter::String(const TCHAR* Name, const FString& Value)
	{
		W->WriteValue(Name, Value);
	}

	void FObjectWriter::StringIfSet(const TCHAR* Name, const FString& Value)
	{
		if (!Value.IsEmpty()) W->WriteValue(Name, Value);
	}

	void FObjectWriter::Int64(const TCHAR* Name, int64 Value)
	{
		W->WriteValue(Name, Value);
	}

	void FObjectWriter::Bool(const TCHAR* Name, bool Value)
	{
		W->WriteValue(Name, Value);
	}

	void FObjectWriter::Null(const TCHAR* Name)
	{
		W->WriteNull(Name);
	}

	void FObjectWriter::RawJson(const TCHAR* Name, const FString& Value)
	{
		W->WriteRawJSONValue(Name, Value.TrimStartAndEnd());
	}

	void FObjectWriter::StringArrayIfSet(const TCHAR* Name, const TArray<FString>& Values)
	{
		if (Values.Num() == 0) return;
		W->WriteArrayStart(Name);
		for (const FString& V : Values) W->WriteValue(V);
		W->WriteArrayEnd();
	}

	void FObjectWriter::Int64Array(const TCHAR* Name, const TArray<int64>& Values)
	{
		W->WriteArrayStart(Name);
		for (const int64 V : Values) W->WriteValue(V);
		W->WriteArrayEnd();
	}

	void FObjectWriter::RawMapIfSet(const TCHAR* Name, const TMap<FString, FString>& Values)
	{
		if (Values.Num() == 0) return;
		W->WriteObjectStart(Name);
		for (const TPair<FString, FString>& V : Values) W->WriteRawJSONValue(V.Key, V.Value.TrimStartAndEnd());
		W->WriteObjectEnd();
	}

	void FObjectWriter::StringMap(const TCHAR* Name, const TMap<FString, FString>& Values)
	{
		W->WriteObjectStart(Name);
		for (const TPair<FString, FString>& V : Values) W->WriteValue(V.Key, V.Value);
		W->WriteObjectEnd();
	}

	void FObjectWriter::BeginObject(const TCHAR* Name)
	{
		W->WriteObjectStart(Name);
	}

	void FObjectWriter::EndObject()
	{
		W->WriteObjectEnd();
	}

	void FObjectWriter::BeginArray(const TCHAR* Name)
	{
		W->WriteArrayStart(Name);
	}

	void FObjectWriter::EndArray()
	{
		W->WriteArrayEnd();
	}

	void FObjectWriter::BeginElementObject()
	{
		W->WriteObjectStart();
	}

	FString FObjectWriter::Close()
	{
		W->WriteObjectEnd();
		W->Close();
		return Text;
	}
}
#endif
