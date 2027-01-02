#pragma once
#include <exception>
#include <string>
#include <utility>

inline std::string DescribeCurrentException(const std::string& aContext)
{
	std::string message = aContext.empty() ? "" : aContext + ": ";

	try
	{
		throw;
	}
	catch (const std::exception& e)
	{
		message += e.what();
	}
	catch (const std::exception* e)
	{
		message += (e ? e->what() : "null exception pointer");
	}
	catch (...)
	{
		message += "unknown exception type";
	}

	return message;
}

template <typename F>
bool RunGuarded(F&& aFunc, std::string& anErrorOut, const std::string& aContext = "")
{
	try
	{
		std::forward<F>(aFunc)();
		return true;
	}
	catch (...)
	{
		anErrorOut = DescribeCurrentException(aContext);
		return false;
	}
}
