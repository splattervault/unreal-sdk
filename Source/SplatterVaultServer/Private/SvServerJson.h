// Copyright (c) SplatterVault. Licensed under the MIT License.

#pragma once

#include "CoreMinimal.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"
#include "SvRawJson.h"

/**
 * The keyed client's JSON: answers read into models and models written as request bodies, without Unreal's JSON DOM
 * (FJsonObject compares keys without case and keeps numbers as doubles). Reads go through FSvRawJson (the player
 * module's tokenizer: exact text, case-sensitive keys); writes through TJsonWriter (int64 written as integers).
 *
 * Every model has two overloads in the global namespace, found by argument-dependent lookup from the templates here:
 *
 *   bool SvJsonRead(const FSvRawJson& R, int32 Node, FMyModel& Out);           // an answer object into the model
 *   void SvJsonWrite(SvServerJson::FObjectWriter& W, const FMyModel& V);        // the model's fields into an open object
 *
 * Reading rules (Unity preview.9 reads answers with Json.NET's default converters into typed models):
 * - a missing field or a JSON null leaves the model's default (and its Has... flag false);
 * - the coercions Json.NET makes are made too: a whole-number string ("42") into an int64 / int32 field, a numeric
 *   string into a double, a number or bool into a string field (its JSON text: 42 -> "42", true -> "true"), and the
 *   strings "true" / "false" (any letter case) into a bool;
 * - everything else fails the read and the call answers invalid_response: an object or array where a scalar belongs
 *   (or a scalar where an object or array belongs), a fraction where a whole number belongs, a whole number beyond
 *   +-(2^53 - 1) (FSvRawJson::Int64's range) or beyond int32 for an int32 field, a non-numeric string for a number,
 *   any other string for a bool;
 * - fields the model does not know are ignored.
 */
namespace SvServerJson
{
	/** A whole number within +-(2^53 - 1) (the API's ids, versions and balances), or a string holding one: exact as int64. */
	bool ReadInt64(const FSvRawJson& R, int32 Node, int64& Out);

	/** A JSON number, or a string holding one. */
	bool ReadDouble(const FSvRawJson& R, int32 Node, double& Out);

	/** A string, or a number / bool as its JSON text. */
	bool ReadString(const FSvRawJson& R, int32 Node, FString& Out);

	/** true / false, or the strings "true" / "false" (any letter case). */
	bool ReadBool(const FSvRawJson& R, int32 Node, bool& Out);

	/** Text is exactly one JSON value (object, array, string, number, true, false or null). */
	bool IsJsonValue(const FString& Text);

	/** One JSON object of an answer read into a model. */
	class FObjectReader
	{
	public:
		FObjectReader(const FSvRawJson& InR, int32 InNode)
			: R(InR), Node(InNode), bOk(InR.Type(InNode) == EJson::Object)
		{
		}

		/** The node was an object and every field read so far had a usable type. */
		bool Ok() const { return bOk; }

		/** Marks the read as failed (a model's own rule). */
		void Fail() { bOk = false; }

		const FSvRawJson& Json() const { return R; }

		/** The member's node when present and not null, else FSvRawJson::None. */
		int32 Field(const TCHAR* Name) const;

		/** The member is present (null included). */
		bool IsPresent(const TCHAR* Name) const { return R.Member(Node, Name) != FSvRawJson::None; }

		void String(const TCHAR* Name, FString& Out);
		void Bool(const TCHAR* Name, bool& Out);
		void Bool(const TCHAR* Name, bool& OutHas, bool& Out);
		void Int64(const TCHAR* Name, int64& Out);
		void Int64(const TCHAR* Name, bool& OutHas, int64& Out);
		void Int32(const TCHAR* Name, int32& Out);
		void Int32(const TCHAR* Name, bool& OutHas, int32& Out);
		void Double(const TCHAR* Name, double& Out);
		void Double(const TCHAR* Name, bool& OutHas, double& Out);
		/** Any value as its exact JSON text (an object the API leaves open, such as stopReasonDetails); empty for missing or null. */
		void RawJson(const TCHAR* Name, FString& OutJson);
		void StringArray(const TCHAR* Name, TArray<FString>& Out);
		void Int64Array(const TCHAR* Name, TArray<int64>& Out);

		/** A nested object (missing or null: default). */
		template <typename T>
		void Object(const TCHAR* Name, T& Out)
		{
			bool bHas = false;
			Object(Name, bHas, Out);
		}

		/** A nested object that may be null: OutHas says it was an object. */
		template <typename T>
		void Object(const TCHAR* Name, bool& OutHas, T& Out)
		{
			OutHas = false;
			Out = T();
			const int32 F = Field(Name);
			if (F == FSvRawJson::None) return;
			if (!SvJsonRead(R, F, Out)) { bOk = false; return; }
			OutHas = true;
		}

		/** An array of objects (missing or null: empty). */
		template <typename T>
		void Array(const TCHAR* Name, TArray<T>& Out)
		{
			Out.Reset();
			const int32 F = Field(Name);
			if (F == FSvRawJson::None) return;
			if (R.Type(F) != EJson::Array) { bOk = false; return; }
			for (const int32 E : R.Elements(F))
			{
				T Item;
				if (!SvJsonRead(R, E, Item)) { bOk = false; return; }
				Out.Add(MoveTemp(Item));
			}
		}

	private:
		/** Node of a present, non-null field of type Want, else None (a wrong type fails the read). */
		int32 Typed(const TCHAR* Name, EJson Want);

		const FSvRawJson& R;
		int32 Node;
		bool bOk;
	};

	/** An answer that is one object, read into T. */
	template <typename T>
	bool ReadText(const FString& Text, T& Out)
	{
		FSvRawJson R;
		Out = T();
		return R.Parse(Text) && SvJsonRead(R, R.Root(), Out);
	}

	/** An answer that is an array of objects. No content (204, empty body) reads as an empty array, as Unity does. */
	template <typename T>
	bool ReadArrayText(const FString& Text, TArray<T>& Out)
	{
		Out.Reset();
		if (Text.TrimStartAndEnd().IsEmpty()) return true;
		FSvRawJson R;
		if (!R.Parse(Text) || R.Type(R.Root()) != EJson::Array) return false;
		for (const int32 E : R.Elements(R.Root()))
		{
			T Item;
			if (!SvJsonRead(R, E, Item)) return false;
			Out.Add(MoveTemp(Item));
		}
		return true;
	}

	/** Writes one JSON object (a request body) field by field, in the order the calls are made. */
	class FObjectWriter
	{
	public:
		FObjectWriter();

		void String(const TCHAR* Name, const FString& Value);
		/** Left out when empty. */
		void StringIfSet(const TCHAR* Name, const FString& Value);
		void Int64(const TCHAR* Name, int64 Value);
		void Int64If(const TCHAR* Name, bool bHas, int64 Value) { if (bHas) Int64(Name, Value); }
		void Bool(const TCHAR* Name, bool Value);
		void BoolIf(const TCHAR* Name, bool bHas, bool Value) { if (bHas) Bool(Name, Value); }
		/** JSON null: a field the caller cleared (never the same as leaving it out). */
		void Null(const TCHAR* Name);
		/** Value is JSON text, written as is (check it with IsJsonValue first). */
		void RawJson(const TCHAR* Name, const FString& Value);
		/** Left out when empty. */
		void StringArrayIfSet(const TCHAR* Name, const TArray<FString>& Values);
		void Int64Array(const TCHAR* Name, const TArray<int64>& Values);
		/** { key: <JSON text> }, keys in the map's order; left out when empty. */
		void RawMapIfSet(const TCHAR* Name, const TMap<FString, FString>& Values);
		/** { key: "text" }, keys in the map's order. */
		void StringMap(const TCHAR* Name, const TMap<FString, FString>& Values);

		void BeginObject(const TCHAR* Name);
		void EndObject();

		/** Opens an array field; elements are written with BeginElementObject ... EndObject, then EndArray. */
		void BeginArray(const TCHAR* Name);
		void EndArray();
		/** Opens one unnamed object inside an open array. */
		void BeginElementObject();

		/** An array of models (their SvJsonWrite), left out when empty. */
		template <typename T>
		void ObjectArrayIfSet(const TCHAR* Name, const TArray<T>& Values)
		{
			if (Values.Num() == 0) return;
			BeginArray(Name);
			for (const T& Value : Values)
			{
				BeginElementObject();
				SvJsonWrite(*this, Value);
				EndObject();
			}
			EndArray();
		}

		/** A nested model (its SvJsonWrite) as the field Name. */
		template <typename T>
		void Object(const TCHAR* Name, const T& Value)
		{
			BeginObject(Name);
			SvJsonWrite(*this, Value);
			EndObject();
		}

		/** Ends the object: the JSON text. */
		FString Close();

	private:
		FString Text;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> W;
	};

	/** A model as a request body: { ...its SvJsonWrite fields }. */
	template <typename T>
	FString WriteBody(const T& Value)
	{
		FObjectWriter W;
		SvJsonWrite(W, Value);
		return W.Close();
	}

	/** A JSON-text map (launch arguments): the first key whose value is not one JSON value, else empty. */
	FString FirstBadRawValue(const TMap<FString, FString>& Values);
}
