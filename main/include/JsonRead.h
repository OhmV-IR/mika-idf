// Reads values out of a JSON text, such as the answer of a web service, without making a copy of it. For answers of which
// only a few values matter. Uses only standard C++, so tests/ can run it on a PC.
//
//   std::string_view current, number;
//   double degrees = 0;
//   bool found = Json_Member(answer, "current", &current) && Json_Member(current, "temperature_2m", &number) &&
//                Json_Number(number, &degrees);
//
// A text that is cut off or is not JSON does no harm: what cannot be read is not found. It does not check the parts that it
// skips any further than it needs to find their end.
#pragma once
#include <functional>
#include <string>
#include <string_view>

// The value of a member of an object, as it is written, such as 12.5 or "Paris" with its quotes. False if there is none
bool Json_Member(std::string_view object, std::string_view name, std::string_view* value);

// Calls `use` with each value of an array, until it returns false. False if this is no array, or if it is cut off or broken
bool Json_Each(std::string_view array, const std::function<bool(std::string_view value)>& use);

// The text of a string, in UTF-8. Control characters become spaces. False if this is no string
bool Json_Text(std::string_view value, std::string* text);

// False if this is no number, or one that is too large
bool Json_Number(std::string_view value, double* number);
