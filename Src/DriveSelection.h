#pragma once

#include <string>

enum class DriveMode
{
	TimeTrial,
	Race
};

enum class DriveCourse
{
	Tsukuba,
	Forest
};

struct DriveSelection
{
	std::string CarId{ "DB06" };
	int BodyColorIndex{};
	bool Automatic{};
	DriveMode Mode{ DriveMode::Race };
	DriveCourse Course{ DriveCourse::Tsukuba };
};
