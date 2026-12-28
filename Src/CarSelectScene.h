#pragma once

#include "Scene.h"
#include "DriveSelection.h"
#include <mutex>
#include <vector>




class CarSelectScene : public Scene
{
private:
	struct VehicleOption
	{
		std::string Id;
		std::string Name;
		class Car* Preview{};
	};

	class CarCamera* m_CarCamera{};
	class EnvCamera* m_EnvCamera[6]{};
	class ShadowCamera* m_ShadowCamera[3]{};

	class Sky*		m_Sky{};
	class Field*	m_Field{};
	std::vector<VehicleOption> m_Vehicles;
	mutable std::mutex m_SelectionMutex;
	DriveSelection m_Selection{};
	size_t m_CarIndex{};
	int m_Focus{};
	size_t m_ColorIndex{};
	int m_StickX{};
	int m_StickY{};
	bool m_MouseDown{};
	bool m_Starting{};
	bool m_HasSelection{};

	class Car* GetPreviewCar() const;
	void SelectOption(int row, int option);
	void ChangeOption(int direction);

public:

	CarSelectScene();
	explicit CarSelectScene(const DriveSelection& selection);
	~CarSelectScene();

	void Load();

	void Update() override;
	void PreDraw() override;
	void DrawEnvStatic(int Index) override;
	void DrawEnv(int Index) override;
	void DrawZPrePass() override;
	void DrawDepth(int Index) override;
	void Draw() override;
	void DrawUI() override;


};

