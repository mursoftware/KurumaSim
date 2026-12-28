#pragma once

#include "Scene.h"
#include "DriveSelection.h"
#include <memory>
#include <mutex>
#include <vector>

class Model;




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

	class Field*	m_Field{};
	std::unique_ptr<Model> m_GarageModel;
	std::vector<VehicleOption> m_Vehicles;
	class Car* m_RenderCar{};
	mutable std::mutex m_SelectionMutex;
	DriveSelection m_Selection{};
	size_t m_CarIndex{};
	int m_Focus{};
	size_t m_ColorIndex{};
	int m_StickX{};
	int m_StickY{};
	bool m_Starting{};
	bool m_HasSelection{};
	int m_BgmVoice{-1};

	class Car* GetPreviewCar() const;
	void DrawGarage(class Camera* drawCamera);
	void SelectOption(int row, int option);
	void ChangeOption(int direction);

public:

	CarSelectScene();
	explicit CarSelectScene(const DriveSelection& selection);
	~CarSelectScene() override;

	void Load();

	void Update() override;
	void PreDraw() override;
	void DrawEnvStatic(int Index) override;
	void DrawEnv(int Index) override;
	bool HasPlanarReflection() const override { return m_RenderCar != nullptr; }
	void DrawPlanarReflection() override;
	void DrawZPrePass() override;
	void DrawDepth(int Index) override;
	void Draw() override;
	void DrawUI() override;


};

