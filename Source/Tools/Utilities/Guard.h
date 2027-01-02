#pragma once
#include <functional>
#include <optional>
#include <utility>

struct NoOp
{
	void operator()() const {}
};

//Allocating
class Guard
{
public:
	Guard() = default;

	explicit Guard(std::function<void()> aFunc)
		: myFunc(std::move(aFunc))
	{
	}

	~Guard()
	{
		if (myFunc)
		{
			myFunc();
		}
	}

	Guard(const Guard&) = delete;
	Guard& operator=(const Guard&) = delete;

private:
	std::function<void()> myFunc;
};

//no alloc
template <typename F = NoOp>
class InlineGuard
{
public:
	InlineGuard() = default;

	explicit InlineGuard(F&& aFunc)
		: myFunc(std::move(aFunc))
	{
	}

	~InlineGuard()
	{
		if (myFunc)
		{
			(*myFunc)();
		}
	}

	InlineGuard(const InlineGuard&) = delete;
	InlineGuard& operator=(const InlineGuard&) = delete;

private:
	std::optional<F> myFunc;
};

template <typename F>
InlineGuard(F&&) -> InlineGuard<F>;
