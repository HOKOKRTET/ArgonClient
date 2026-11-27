/* Copyright © 2026 BestProject Team */
#include "fgf_weather.h"

#include <base/math.h>

#include <engine/shared/config.h>
#include <engine/storage.h>

#include <base/time.h>

#include <generated/client_data.h>

#include <game/client/components/particles.h>
#include <game/client/gameclient.h>
#include <game/collision.h>

#include "own_tee.h"

#include <algorithm>
#include <cmath>

static constexpr float VIEW_MARGIN = 120.0f;

void CFgfWeather::OnInit()
{
	m_GlowTexture = FgfGlow::CreateGlowTexture(Graphics());
	m_AuroraTexture = Graphics()->LoadTexture("BestClient/aurora_veil.png", IStorage::TYPE_ALL);
}

void CFgfWeather::OnReset()
{
	m_NumDrops = 0;
	m_NumSplashes = 0;
	m_SpawnAccumulator = 0.0f;
	m_LightningFlash = 0.0f;
	m_NextLightning = 0.0f;
}

CFgfWeather::CDrop *CFgfWeather::NewDrop()
{
	if(m_NumDrops >= MAX_DROPS)
		return nullptr;
	CDrop *pDrop = &m_aDrops[m_NumDrops++];
	*pDrop = CDrop{};
	return pDrop;
}

void CFgfWeather::Splash(vec2 Pos)
{
	const int Count = 2 + (int)random_float(0.0f, 2.99f);
	for(int i = 0; i < Count && m_NumSplashes < MAX_SPLASHES; i++)
	{
		CSplash &Splash = m_aSplashes[m_NumSplashes++];
		Splash.m_Pos = Pos;
		Splash.m_Vel = vec2(random_float(-70.0f, 70.0f), random_float(-120.0f, -50.0f));
		Splash.m_Life = 0.0f;
		Splash.m_LifeSpan = random_float(0.2f, 0.35f);
		Splash.m_Size = random_float(2.0f, 3.2f);
	}
}

void CFgfWeather::Spawn(const CScreenRect &View, float Passed, float Time)
{
	const float Amount = g_Config.m_BcWeatherAmount / 100.0f;
	const float Width = View.m_BottomRight.x - View.m_TopLeft.x + VIEW_MARGIN * 2.0f;
	const float Height = View.m_BottomRight.y - View.m_TopLeft.y + VIEW_MARGIN * 2.0f;
	const float Area = Width / 1400.0f;

	if(m_Kind == FGF_WEATHER_FIREFLIES)
	{
		const int Wanted = std::min(MAX_DROPS, (int)(24.0f * Amount * Area * Height / 800.0f));
		for(int Tries = 0; m_NumDrops < Wanted && Tries < 8; Tries++)
		{
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN),
				random_float(View.m_TopLeft.y - VIEW_MARGIN, View.m_BottomRight.y + VIEW_MARGIN));
			if(Collision()->CheckPoint(Pos))
				continue;
			CDrop *pDrop = NewDrop();
			pDrop->m_Pos = Pos;
			pDrop->m_Vel = direction(random_float(0.0f, 2.0f * pi)) * random_float(10.0f, 25.0f);
			pDrop->m_LifeSpan = random_float(5.0f, 10.0f);
			pDrop->m_Size = random_float(0.8f, 1.2f);
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
		}
		return;
	}

	if(m_Kind == FGF_WEATHER_EMBERS)
	{
		const int Wanted = std::min(MAX_DROPS, (int)(55.0f * Amount * Area * Height / 800.0f));
		for(int Tries = 0; m_NumDrops < Wanted && Tries < 12; Tries++)
		{
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN),
				random_float(View.m_BottomRight.y - 120.0f, View.m_BottomRight.y + VIEW_MARGIN));
			if(Collision()->CheckPoint(Pos))
				continue;
			CDrop *pDrop = NewDrop();
			pDrop->m_Pos = Pos;
			pDrop->m_Vel = vec2(random_float(-40.0f, 40.0f), random_float(-145.0f, -55.0f));
			pDrop->m_LifeSpan = random_float(3.0f, 6.5f);
			pDrop->m_Size = random_float(0.85f, 1.6f);
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
		}
		return;
	}

	if(m_Kind == FGF_WEATHER_METEORS)
	{
		const float AverageLife = 0.55f;
		const float Wanted = 22.0f * Amount * Area * Height / 800.0f;
		m_SpawnAccumulator += Passed * Wanted / AverageLife;
		int Tries = 0;
		while(m_SpawnAccumulator >= 1.0f && Tries < 80)
		{
			Tries++;
			m_SpawnAccumulator -= 1.0f;
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN * 2.0f),
				random_float(View.m_TopLeft.y - VIEW_MARGIN * 2.0f, View.m_TopLeft.y + 120.0f));
			CDrop *pDrop = NewDrop();
			if(!pDrop) break;
			pDrop->m_Pos = Pos;
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
			pDrop->m_Vel = vec2(random_float(-1350.0f, -950.0f), random_float(780.0f, 1180.0f));
			pDrop->m_LifeSpan = random_float(0.45f, 0.85f);
			pDrop->m_Size = random_float(1.2f, 2.2f);
		}
		m_SpawnAccumulator = std::min(m_SpawnAccumulator, 5.0f);
		return;
	}

	if(m_Kind == FGF_WEATHER_CYBER_RAIN)
	{
		const float AverageLife = 0.5f;
		const float Wanted = 180.0f * Amount * Area * Height / 800.0f;
		m_SpawnAccumulator += Passed * Wanted / AverageLife;
		int Tries = 0;
		while(m_SpawnAccumulator >= 1.0f && Tries < 250)
		{
			Tries++;
			m_SpawnAccumulator -= 1.0f;
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN),
				random_float(View.m_TopLeft.y - VIEW_MARGIN, View.m_TopLeft.y + 40.0f));
			CDrop *pDrop = NewDrop();
			if(!pDrop) break;
			pDrop->m_Pos = Pos;
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
			pDrop->m_Vel = vec2(random_float(-15.0f, 15.0f), random_float(950.0f, 1400.0f));
			pDrop->m_LifeSpan = random_float(0.35f, 0.75f);
			pDrop->m_Size = random_float(1.0f, 2.0f);
		}
		m_SpawnAccumulator = std::min(m_SpawnAccumulator, 5.0f);
		return;
	}

	if(m_Kind == FGF_WEATHER_AURORA)
	{
		const int Wanted = std::min(MAX_DROPS, (int)(45.0f * Amount * Area * Height / 800.0f));
		for(int Tries = 0; m_NumDrops < Wanted && Tries < 10; Tries++)
		{
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN),
				random_float(View.m_TopLeft.y - VIEW_MARGIN, View.m_BottomRight.y + VIEW_MARGIN));
			if(Collision()->CheckPoint(Pos))
				continue;
			CDrop *pDrop = NewDrop();
			if(!pDrop) break;
			pDrop->m_Pos = Pos;
			pDrop->m_Vel = vec2(random_float(-25.0f, 25.0f), random_float(-15.0f, 15.0f));
			pDrop->m_LifeSpan = random_float(4.0f, 9.0f);
			pDrop->m_Size = random_float(1.2f, 2.8f);
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
		}
		return;
	}

	if(m_Kind == FGF_WEATHER_BLOOD_MOON)
	{
		const int Wanted = std::min(MAX_DROPS, (int)(65.0f * Amount * Area * Height / 800.0f));
		for(int Tries = 0; m_NumDrops < Wanted && Tries < 15; Tries++)
		{
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN),
				random_float(View.m_TopLeft.y - VIEW_MARGIN, View.m_BottomRight.y + VIEW_MARGIN));
			if(Collision()->CheckPoint(Pos))
				continue;
			CDrop *pDrop = NewDrop();
			if(!pDrop) break;
			pDrop->m_Pos = Pos;
			const bool Rising = (Tries % 2 == 0);
			pDrop->m_Vel = Rising ? vec2(random_float(-30.0f, 30.0f), random_float(-120.0f, -40.0f))
						  : vec2(random_float(-40.0f, 40.0f), random_float(40.0f, 110.0f));
			pDrop->m_LifeSpan = random_float(3.5f, 7.5f);
			pDrop->m_Size = random_float(1.0f, 2.6f);
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
		}
		return;
	}

	if(m_Kind == FGF_WEATHER_SANDSTORM)
	{
		const float AverageLife = 0.35f;
		const float Wanted = 260.0f * Amount * Area * Height / 800.0f;
		m_SpawnAccumulator += Passed * Wanted / AverageLife;
		int Tries = 0;
		while(m_SpawnAccumulator >= 1.0f && Tries < 350)
		{
			Tries++;
			m_SpawnAccumulator -= 1.0f;
			const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN * 2.0f, View.m_TopLeft.x + 80.0f),
				random_float(View.m_TopLeft.y - VIEW_MARGIN, View.m_BottomRight.y + VIEW_MARGIN));
			CDrop *pDrop = NewDrop();
			if(!pDrop) break;
			pDrop->m_Pos = Pos;
			pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
			pDrop->m_Vel = vec2(random_float(1500.0f, 2400.0f), random_float(80.0f, 280.0f));
			pDrop->m_LifeSpan = random_float(0.25f, 0.45f);
			pDrop->m_Size = random_float(1.1f, 2.2f);
		}
		m_SpawnAccumulator = std::min(m_SpawnAccumulator, 5.0f);
		return;
	}

	const bool Snow = m_Kind == FGF_WEATHER_SNOW;
	const bool Storm = m_Kind == FGF_WEATHER_STORM;
	const bool Sakura = m_Kind == FGF_WEATHER_SAKURA;
	const float AverageLife = Snow ? 5.0f : (Sakura ? 6.0f : (Storm ? 0.32f : 0.45f));
	const float Wanted = (Snow ? 110.0f : (Sakura ? 75.0f : (Storm ? 240.0f : 170.0f))) * Amount * Area * Height / 800.0f;
	m_SpawnAccumulator += Passed * Wanted / AverageLife;
	int Tries = 0;
	while(m_SpawnAccumulator >= 1.0f && Tries < 400)
	{
		Tries++;
		const vec2 Pos(random_float(View.m_TopLeft.x - VIEW_MARGIN, View.m_BottomRight.x + VIEW_MARGIN),
			random_float(View.m_TopLeft.y - VIEW_MARGIN, View.m_BottomRight.y + VIEW_MARGIN));
		if(Collision()->CheckPoint(Pos))
			continue;
		m_SpawnAccumulator -= 1.0f;
		CDrop *pDrop = NewDrop();
		if(!pDrop)
		{
			m_SpawnAccumulator = 0.0f;
			break;
		}
		pDrop->m_Pos = Pos;
		pDrop->m_Phase = random_float(0.0f, 2.0f * pi);
		if(Snow)
		{
			pDrop->m_Vel = vec2(random_float(-15.0f, 15.0f), random_float(35.0f, 70.0f));
			pDrop->m_LifeSpan = random_float(3.0f, 7.0f);
			pDrop->m_Size = random_float(3.0f, 7.0f);
		}
		else if(Sakura)
		{
			pDrop->m_Vel = vec2(random_float(45.0f, 95.0f), random_float(35.0f, 75.0f));
			pDrop->m_LifeSpan = random_float(4.0f, 8.0f);
			pDrop->m_Size = random_float(2.0f, 3.8f);
		}
		else if(Storm)
		{
			pDrop->m_Vel = vec2(280.0f + random_float(-45.0f, 45.0f), random_float(1150.0f, 1550.0f));
			pDrop->m_LifeSpan = random_float(0.25f, 0.45f);
			pDrop->m_Size = random_float(1.1f, 1.6f);
		}
		else // Rain
		{
			pDrop->m_Vel = vec2(90.0f + random_float(-20.0f, 20.0f), random_float(850.0f, 1050.0f));
			pDrop->m_LifeSpan = random_float(0.3f, 0.6f);
			pDrop->m_Size = random_float(0.8f, 1.2f);
		}
	}
	m_SpawnAccumulator = std::min(m_SpawnAccumulator, 5.0f);
}

void CFgfWeather::Update(const CScreenRect &View, float Passed, float Time)
{
	const float Left = View.m_TopLeft.x - VIEW_MARGIN * 2.0f;
	const float Right = View.m_BottomRight.x + VIEW_MARGIN * 2.0f;
	const float Top = View.m_TopLeft.y - VIEW_MARGIN * 2.0f;
	const float Bottom = View.m_BottomRight.y + VIEW_MARGIN * 2.0f;

	for(int i = 0; i < m_NumDrops;)
	{
		CDrop &Drop = m_aDrops[i];
		Drop.m_Life += Passed;
		bool Dead = Drop.m_Life >= Drop.m_LifeSpan ||
			    Drop.m_Pos.x < Left || Drop.m_Pos.x > Right || Drop.m_Pos.y < Top || Drop.m_Pos.y > Bottom;

		if(!Dead && !Drop.m_Settled)
		{
			vec2 Vel = Drop.m_Vel;
			if(m_Kind == FGF_WEATHER_SNOW)
			{
				Vel.x += std::sin(Time * 1.3f + Drop.m_Phase) * 25.0f;
			}
			else if(m_Kind == FGF_WEATHER_SAKURA)
			{
				Vel.x += std::sin(Time * 2.0f + Drop.m_Phase) * 35.0f;
				Vel.y += std::sin(Time * 3.2f + Drop.m_Phase) * 12.0f;
			}
			else if(m_Kind == FGF_WEATHER_EMBERS)
			{
				Vel.x += std::sin(Time * 2.6f + Drop.m_Phase) * 22.0f;
			}
			else if(m_Kind == FGF_WEATHER_FIREFLIES)
			{
				const float Turn = std::sin(Time * 0.7f + Drop.m_Phase * 3.0f) * 1.6f;
				const float Speed = length(Drop.m_Vel);
				Drop.m_Vel = direction(angle(Drop.m_Vel) + Turn * Passed) * Speed;
				Vel = Drop.m_Vel + vec2(0.0f, std::sin(Time * 2.1f + Drop.m_Phase) * 8.0f);
			}
			else if(m_Kind == FGF_WEATHER_AURORA)
			{
				Vel.y += std::sin(Time * 1.5f + Drop.m_Phase) * 14.0f;
				Vel.x += std::cos(Time * 1.1f + Drop.m_Phase) * 18.0f;
			}
			else if(m_Kind == FGF_WEATHER_BLOOD_MOON)
			{
				Vel.x += std::sin(Time * 2.4f + Drop.m_Phase) * 22.0f;
			}
			else if(m_Kind == FGF_WEATHER_SANDSTORM)
			{
				Vel.y += std::sin(Time * 3.8f + Drop.m_Phase) * 30.0f;
			}

			const vec2 Next = Drop.m_Pos + Vel * Passed;
			if(Collision()->CheckPoint(Next))
			{
				if(m_Kind == FGF_WEATHER_RAIN || m_Kind == FGF_WEATHER_STORM || m_Kind == FGF_WEATHER_CYBER_RAIN)
				{
					vec2 Hit = Drop.m_Pos;
					Collision()->IntersectLine(Drop.m_Pos, Next, &Hit, nullptr);
					Splash(Hit - vec2(0.0f, 1.0f));
					Dead = true;
				}
				else if(m_Kind == FGF_WEATHER_SNOW)
				{
					Drop.m_Settled = true;
					Drop.m_LifeSpan = Drop.m_Life + random_float(1.5f, 3.0f);
				}
				else if(m_Kind == FGF_WEATHER_SAKURA)
				{
					Drop.m_Settled = true;
					Drop.m_LifeSpan = Drop.m_Life + random_float(1.0f, 2.5f);
				}
				else if(m_Kind == FGF_WEATHER_METEORS || m_Kind == FGF_WEATHER_SANDSTORM)
				{
					Dead = true;
				}
				else
				{
					Drop.m_Vel = -Drop.m_Vel;
				}
			}
			else
				Drop.m_Pos = Next;
		}

		if(Dead)
		{
			Drop = m_aDrops[--m_NumDrops];
			continue;
		}
		i++;
	}

	for(int i = 0; i < m_NumSplashes;)
	{
		CSplash &Splash = m_aSplashes[i];
		Splash.m_Life += Passed;
		if(Splash.m_Life >= Splash.m_LifeSpan)
		{
			Splash = m_aSplashes[--m_NumSplashes];
			continue;
		}
		Splash.m_Vel.y += 600.0f * Passed;
		Splash.m_Pos += Splash.m_Vel * Passed;
		i++;
	}
}

static ColorRGBA WeatherColor(int Kind)
{
	unsigned Packed = g_Config.m_BcWeatherSnowColor;
	if(Kind == FGF_WEATHER_RAIN)
		Packed = g_Config.m_BcWeatherRainColor;
	else if(Kind == FGF_WEATHER_FIREFLIES)
		Packed = g_Config.m_BcWeatherFireflyColor;
	else if(Kind == FGF_WEATHER_STORM)
		Packed = g_Config.m_BcWeatherStormColor;
	else if(Kind == FGF_WEATHER_EMBERS)
		Packed = g_Config.m_BcWeatherEmbersColor;
	else if(Kind == FGF_WEATHER_SAKURA)
		Packed = g_Config.m_BcWeatherSakuraColor;
	else if(Kind == FGF_WEATHER_METEORS)
		Packed = g_Config.m_BcWeatherMeteorsColor;
	else if(Kind == FGF_WEATHER_CYBER_RAIN)
		Packed = g_Config.m_BcWeatherCyberRainColor;
	else if(Kind == FGF_WEATHER_AURORA)
		Packed = g_Config.m_BcWeatherAuroraColor;
	else if(Kind == FGF_WEATHER_BLOOD_MOON)
		Packed = g_Config.m_BcWeatherBloodMoonColor;
	else if(Kind == FGF_WEATHER_SANDSTORM)
		Packed = g_Config.m_BcWeatherSandstormColor;
	return color_cast<ColorRGBA>(ColorHSLA(Packed));
}

void CFgfWeather::Draw(float Time)
{
	Graphics()->TextureSet(m_GlowTexture);
	const ColorRGBA Color = WeatherColor(m_Kind);

	if(m_Kind == FGF_WEATHER_FIREFLIES)
	{
		const bool Rainbow = g_Config.m_BcWeatherFireflyRainbow != 0;
		const ColorRGBA CoreBase = FgfGlow::Whiten(Color, 0.55f);
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetRotation(0.0f);
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			ColorRGBA FireflyColor = Color;
			ColorRGBA Core = CoreBase;
			if(Rainbow)
			{
				float Hue = std::fmod(Time * 0.18f + Drop.m_Phase * 0.20f + (float)i * 0.04f, 1.0f);
				if(Hue < 0.0f)
					Hue += 1.0f;
				FireflyColor = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.95f, 0.58f));
				Core = FgfGlow::Whiten(FireflyColor, 0.65f);
			}
			const float Fade = std::min(1.0f, std::min(Drop.m_Life, Drop.m_LifeSpan - Drop.m_Life) / 1.0f);
			const float Blink = std::pow(0.5f + 0.5f * std::sin(Time * 2.2f + Drop.m_Phase), 3.0f);
			const float Alpha = Fade * mix(0.15f, 1.0f, Blink);
			Graphics()->SetColor(FireflyColor.r, FireflyColor.g, FireflyColor.b, 0.45f * Alpha);
			IGraphics::CQuadItem Glow(Drop.m_Pos.x, Drop.m_Pos.y, 30.0f * Drop.m_Size, 30.0f * Drop.m_Size);
			Graphics()->QuadsDraw(&Glow, 1);
			Graphics()->SetColor(Core.r, Core.g, Core.b, Alpha);
			IGraphics::CQuadItem CoreQuad(Drop.m_Pos.x, Drop.m_Pos.y, 6.0f * Drop.m_Size, 6.0f * Drop.m_Size);
			Graphics()->QuadsDraw(&CoreQuad, 1);
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
		return;
	}

	if(m_Kind == FGF_WEATHER_EMBERS)
	{
		const ColorRGBA Core = FgfGlow::Whiten(Color, 0.70f);
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetRotation(0.0f);
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.5f, (Drop.m_LifeSpan - Drop.m_Life) / 0.8f), 0.0f, 1.0f);
			const float Flicker = 0.65f + 0.35f * std::sin(Time * 7.5f + Drop.m_Phase * 4.0f);
			const float Alpha = Fade * Flicker;

			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.45f * Alpha);
			IGraphics::CQuadItem Glow(Drop.m_Pos.x, Drop.m_Pos.y, 22.0f * Drop.m_Size, 22.0f * Drop.m_Size);
			Graphics()->QuadsDraw(&Glow, 1);

			Graphics()->SetColor(Core.r, Core.g, Core.b, 0.95f * Alpha);
			IGraphics::CQuadItem Spark(Drop.m_Pos.x, Drop.m_Pos.y, 4.5f * Drop.m_Size, 4.5f * Drop.m_Size);
			Graphics()->QuadsDraw(&Spark, 1);
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
		return;
	}

	if(m_Kind == FGF_WEATHER_METEORS)
	{
		const ColorRGBA Core = FgfGlow::Whiten(Color, 0.80f);
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.08f, (Drop.m_LifeSpan - Drop.m_Life) / 0.12f), 0.0f, 1.0f);
			Graphics()->QuadsSetRotation(angle(Drop.m_Vel));

			// Long luminous tail streak
			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.65f * Fade);
			IGraphics::CQuadItem Tail(Drop.m_Pos.x, Drop.m_Pos.y, 75.0f * Drop.m_Size, 3.5f * Drop.m_Size);
			Graphics()->QuadsDraw(&Tail, 1);

			// Bright shooting star core
			Graphics()->QuadsSetRotation(0.0f);
			Graphics()->SetColor(Core.r, Core.g, Core.b, 0.95f * Fade);
			IGraphics::CQuadItem Head(Drop.m_Pos.x, Drop.m_Pos.y, 14.0f * Drop.m_Size, 14.0f * Drop.m_Size);
			Graphics()->QuadsDraw(&Head, 1);
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
		return;
	}

	if(m_Kind == FGF_WEATHER_SAKURA)
	{
		Graphics()->BlendNormal();
		Graphics()->QuadsBegin();
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.6f, (Drop.m_LifeSpan - Drop.m_Life) / 1.0f), 0.0f, 1.0f);
			const float Spin = Drop.m_Phase + Time * 0.9f + std::sin(Time * 2.2f + Drop.m_Phase) * 0.45f;
			Graphics()->QuadsSetRotation(Spin);
			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.88f * Fade);
			IGraphics::CQuadItem Petal(Drop.m_Pos.x, Drop.m_Pos.y, 7.5f * Drop.m_Size, 4.2f * Drop.m_Size);
			Graphics()->QuadsDraw(&Petal, 1);
		}
		Graphics()->QuadsSetRotation(0.0f);
		Graphics()->QuadsEnd();
		return;
	}

	if(m_Kind == FGF_WEATHER_SNOW)
	{
		const IGraphics::CTextureHandle FlakeTexture = GameClient()->m_ExtrasSkin.m_SpriteParticleSnowflake;
		const bool Sprite = g_Config.m_BcWeatherSnowflakes != 0 && FlakeTexture.IsValid();
		Graphics()->TextureSet(Sprite ? FlakeTexture : m_GlowTexture);
		Graphics()->BlendNormal();
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.5f, (Drop.m_LifeSpan - Drop.m_Life) / 1.0f), 0.0f, 1.0f);
			const float Spin = Drop.m_Phase + Time * (Drop.m_Phase < pi ? 0.4f : -0.4f);
			Graphics()->QuadsSetRotation(Sprite ? Spin : 0.0f);
			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.9f * Fade);
			const float Size = Sprite ? Drop.m_Size * 3.4f : Drop.m_Size;
			IGraphics::CQuadItem Flake(Drop.m_Pos.x, Drop.m_Pos.y, Size, Size);
			Graphics()->QuadsDraw(&Flake, 1);
		}
		Graphics()->QuadsSetRotation(0.0f);
		Graphics()->QuadsEnd();
		return;
	}

	if(m_Kind == FGF_WEATHER_CYBER_RAIN)
	{
		const ColorRGBA Core = FgfGlow::Whiten(Color, 0.92f);
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();

		// Cascading matrix digital rain streams
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.05f, (Drop.m_LifeSpan - Drop.m_Life) / 0.08f), 0.0f, 1.0f);
			const float Jitter = std::sin(Time * 32.0f + Drop.m_Phase * 7.0f) * 0.8f;

			// 1. Trailing phosphor digital rain code nodes (4 segmented blocks decaying in intensity)
			for(int seg = 1; seg <= 4; ++seg)
			{
				float SegFade = Fade * (1.0f - (float)seg * 0.22f);
				float SegOffset = (float)seg * (7.0f * Drop.m_Size);
				Graphics()->SetColor(Color.r, Color.g, Color.b, 0.72f * SegFade);
				IGraphics::CQuadItem SegBlock(Drop.m_Pos.x + Jitter, Drop.m_Pos.y - SegOffset, 2.4f * Drop.m_Size, 5.0f * Drop.m_Size);
				Graphics()->QuadsDraw(&SegBlock, 1);
			}

			// 2. High-energy incandescent white/cyan leading glyph head
			Graphics()->SetColor(Core.r, Core.g, Core.b, 0.98f * Fade);
			IGraphics::CQuadItem Head(Drop.m_Pos.x + Jitter, Drop.m_Pos.y, 4.6f * Drop.m_Size, 4.6f * Drop.m_Size);
			Graphics()->QuadsDraw(&Head, 1);

			// 3. Digital bloom halo around head
			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.40f * Fade);
			IGraphics::CQuadItem Bloom(Drop.m_Pos.x + Jitter, Drop.m_Pos.y, 14.0f * Drop.m_Size, 14.0f * Drop.m_Size);
			Graphics()->QuadsDraw(&Bloom, 1);
		}

		// 4. Digital impact splash pixel fragments
		for(int i = 0; i < m_NumSplashes; i++)
		{
			const CSplash &Splash = m_aSplashes[i];
			const float Fade = 1.0f - Splash.m_Life / Splash.m_LifeSpan;
			Graphics()->SetColor(Core.r, Core.g, Core.b, 0.90f * Fade);
			IGraphics::CQuadItem Spark(Splash.m_Pos.x, Splash.m_Pos.y, Splash.m_Size * 1.5f, Splash.m_Size * 1.5f);
			Graphics()->QuadsDraw(&Spark, 1);
		}

		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
		return;
	}

	if(m_Kind == FGF_WEATHER_AURORA)
	{
		const vec2 Center = GameClient()->m_Camera.m_Center;
		const CScreenRect View = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f,
			0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);

		Graphics()->BlendAdditive();

		// 1. Procedural deep-space celestial starfield in the background
		Graphics()->TextureSet(m_GlowTexture);
		Graphics()->QuadsBegin();
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Twinkle = 0.45f + 0.55f * std::sin(Time * 3.5f + Drop.m_Phase);
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.8f, (Drop.m_LifeSpan - Drop.m_Life) / 1.0f), 0.0f, 1.0f);
			Graphics()->SetColor(0.85f, 0.92f, 1.0f, 0.85f * Twinkle * Fade);
			IGraphics::CQuadItem Star(Drop.m_Pos.x, Drop.m_Pos.y, 4.2f * Drop.m_Size, 4.2f * Drop.m_Size);
			Graphics()->QuadsDraw(&Star, 1);
		}
		Graphics()->QuadsEnd();

		// 2. Textured Celestial Aurora Curtains using m_AuroraTexture
		if(m_AuroraTexture.IsValid())
			Graphics()->TextureSet(m_AuroraTexture);
		else
			Graphics()->TextureSet(m_GlowTexture);

		Graphics()->QuadsBegin();

		const int Segments = 28;
		const float Width = View.m_BottomRight.x - View.m_TopLeft.x + 300.0f;
		const float Step = Width / (float)Segments;
		const float SkyY = View.m_TopLeft.y + 110.0f;

		for(int Layer = 0; Layer < 3; Layer++)
		{
			const float LayerOffset = Layer * 38.0f;
			const float LayerSpeed = 0.45f + Layer * 0.25f;
			const float CurtainHeight = 110.0f + Layer * 25.0f;

			ColorRGBA LayerCol = (Layer == 0) ?
				Color :
				((Layer == 1) ? ColorRGBA(0.15f, 0.85f, 0.95f, 0.80f) : ColorRGBA(0.65f, 0.25f, 0.95f, 0.75f));
			LayerCol.a = (0.35f - Layer * 0.07f);

			for(int s = 0; s < Segments; ++s)
			{
				float x1 = View.m_TopLeft.x - 150.0f + (float)s * Step;
				float x2 = x1 + Step;

				float Wave1 = std::sin(Time * LayerSpeed + x1 * 0.0028f) * 60.0f + std::cos(Time * 0.65f + x1 * 0.005f) * 26.0f;
				float Wave2 = std::sin(Time * LayerSpeed + x2 * 0.0028f) * 60.0f + std::cos(Time * 0.65f + x2 * 0.005f) * 26.0f;

				float y1 = SkyY + LayerOffset + Wave1;
				float y2 = SkyY + LayerOffset + Wave2;

				float u1 = (float)s / (float)Segments;
				float u2 = (float)(s + 1) / (float)Segments;

				Graphics()->QuadsSetSubset(u1, 0.0f, u2, 1.0f);
				Graphics()->SetColor(LayerCol);

				IGraphics::CFreeformItem Band(
					vec2(x1, y1 - CurtainHeight * 0.5f),
					vec2(x2, y2 - CurtainHeight * 0.5f),
					vec2(x2, y2 + CurtainHeight * 0.5f),
					vec2(x1, y1 + CurtainHeight * 0.5f)
				);
				Graphics()->QuadsDrawFreeform(&Band, 1);
			}
		}

		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
		return;
	}

	if(m_Kind == FGF_WEATHER_BLOOD_MOON)
	{
		const vec2 Center = GameClient()->m_Camera.m_Center;
		const CScreenRect View = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f,
			0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);

		Graphics()->BlendAdditive();
		Graphics()->TextureSet(m_GlowTexture);
		Graphics()->QuadsBegin();

		// 1. Celestial Blood Moon in the sky
		vec2 MoonPos(View.m_TopLeft.x + (View.m_BottomRight.x - View.m_TopLeft.x) * 0.78f, View.m_TopLeft.y + 140.0f);
		float MoonRadius = 68.0f;

		// Outer pulsing atmospheric corona halo
		float CoronaPulse = std::sin(Time * 1.8f) * 0.08f + 0.92f;
		Graphics()->SetColor(Color.r, Color.g, Color.b, 0.35f * CoronaPulse);
		IGraphics::CQuadItem Corona(MoonPos.x, MoonPos.y, MoonRadius * 3.8f, MoonRadius * 3.8f);
		Graphics()->QuadsDraw(&Corona, 1);

		Graphics()->SetColor(Color.r * 1.1f, Color.g * 0.6f, Color.b * 0.6f, 0.55f * CoronaPulse);
		IGraphics::CQuadItem InnerHalo(MoonPos.x, MoonPos.y, MoonRadius * 2.1f, MoonRadius * 2.1f);
		Graphics()->QuadsDraw(&InnerHalo, 1);

		// Core blood moon sphere
		Graphics()->SetColor(1.0f, 0.18f, 0.22f, 0.95f);
		IGraphics::CQuadItem LunarCore(MoonPos.x, MoonPos.y, MoonRadius, MoonRadius);
		Graphics()->QuadsDraw(&LunarCore, 1);

		// 2. Drifting spirit embers and ash rising through the world
		const ColorRGBA Core = FgfGlow::Whiten(Color, 0.75f);
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.5f, (Drop.m_LifeSpan - Drop.m_Life) / 0.8f), 0.0f, 1.0f);
			const float Pulse = 0.85f + 0.15f * std::sin(Time * 4.0f + Drop.m_Phase);

			// Crimson spirit aura
			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.50f * Fade * Pulse);
			IGraphics::CQuadItem Aura(Drop.m_Pos.x, Drop.m_Pos.y, 16.0f * Drop.m_Size, 16.0f * Drop.m_Size);
			Graphics()->QuadsDraw(&Aura, 1);

			// Fiery ember core
			Graphics()->SetColor(Core.r, Core.g, Core.b, 0.92f * Fade);
			IGraphics::CQuadItem Mote(Drop.m_Pos.x, Drop.m_Pos.y, 4.2f * Drop.m_Size, 4.2f * Drop.m_Size);
			Graphics()->QuadsDraw(&Mote, 1);
		}

		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
		return;
	}

	if(m_Kind == FGF_WEATHER_SANDSTORM)
	{
		const vec2 Center = GameClient()->m_Camera.m_Center;
		const CScreenRect View = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f,
			0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);

		// 1. Soft atmospheric dust haze sheets across the view
		Graphics()->BlendNormal();
		Graphics()->TextureSet(m_GlowTexture);
		Graphics()->QuadsBegin();

		float HazeW = View.m_BottomRight.x - View.m_TopLeft.x + 200.0f;
		float HazeH = View.m_BottomRight.y - View.m_TopLeft.y + 200.0f;
		Graphics()->SetColor(Color.r, Color.g, Color.b, 0.22f);
		IGraphics::CQuadItem DustHaze(Center.x, Center.y, HazeW, HazeH);
		Graphics()->QuadsDraw(&DustHaze, 1);

		// 2. High-speed streaking desert sand grains
		Graphics()->TextureClear();
		for(int i = 0; i < m_NumDrops; i++)
		{
			const CDrop &Drop = m_aDrops[i];
			const float Fade = std::clamp(std::min(Drop.m_Life / 0.04f, (Drop.m_LifeSpan - Drop.m_Life) / 0.06f), 0.0f, 1.0f);
			Graphics()->QuadsSetRotation(angle(Drop.m_Vel));

			float StreakLen = (48.0f + (Drop.m_Size * 18.0f));
			float StreakThick = 2.4f * Drop.m_Size;
			Graphics()->SetColor(Color.r, Color.g, Color.b, 0.72f * Fade);
			IGraphics::CQuadItem SandStreak(Drop.m_Pos.x, Drop.m_Pos.y, StreakLen, StreakThick);
			Graphics()->QuadsDraw(&SandStreak, 1);
		}
		Graphics()->QuadsSetRotation(0.0f);
		Graphics()->QuadsEnd();
		return;
	}

	// Storm / Rain
	Graphics()->BlendNormal();

	// Thunderstorm lightning screen flash
	if(m_Kind == FGF_WEATHER_STORM && m_LightningFlash > 0.01f)
	{
		const vec2 Center = GameClient()->m_Camera.m_Center;
		const CScreenRect View = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f,
			0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
		Graphics()->TextureClear();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(0.92f, 0.96f, 1.0f, m_LightningFlash * 0.42f);
		IGraphics::CQuadItem Flash(View.m_TopLeft.x - 50.0f, View.m_TopLeft.y - 50.0f,
			View.m_BottomRight.x - View.m_TopLeft.x + 100.0f,
			View.m_BottomRight.y - View.m_TopLeft.y + 100.0f);
		Graphics()->QuadsDrawTL(&Flash, 1);
		Graphics()->QuadsEnd();
		Graphics()->TextureSet(m_GlowTexture);
	}

	Graphics()->QuadsBegin();
	for(int i = 0; i < m_NumDrops; i++)
	{
		const CDrop &Drop = m_aDrops[i];
		Graphics()->QuadsSetRotation(angle(Drop.m_Vel));
		const float Fade = std::clamp(std::min(Drop.m_Life / 0.05f, (Drop.m_LifeSpan - Drop.m_Life) / 0.05f), 0.0f, 1.0f);
		const float StreakLen = (m_Kind == FGF_WEATHER_STORM ? 34.0f : 26.0f) * Drop.m_Size;
		const float Thickness = m_Kind == FGF_WEATHER_STORM ? 2.4f : 2.2f;
		Graphics()->SetColor(Color.r, Color.g, Color.b, 0.65f * Drop.m_Size * Fade);
		IGraphics::CQuadItem Streak(Drop.m_Pos.x, Drop.m_Pos.y, StreakLen, Thickness);
		Graphics()->QuadsDraw(&Streak, 1);
	}
	Graphics()->QuadsSetRotation(0.0f);
	const ColorRGBA SplashColor = FgfGlow::Whiten(Color, 0.45f);
	for(int i = 0; i < m_NumSplashes; i++)
	{
		const CSplash &Splash = m_aSplashes[i];
		const float Fade = 1.0f - Splash.m_Life / Splash.m_LifeSpan;
		Graphics()->SetColor(SplashColor.r, SplashColor.g, SplashColor.b, 0.7f * Fade);
		IGraphics::CQuadItem Droplet(Splash.m_Pos.x, Splash.m_Pos.y, Splash.m_Size, Splash.m_Size);
		Graphics()->QuadsDraw(&Droplet, 1);
	}
	Graphics()->QuadsEnd();
}

void CFgfWeather::AmbientDust()
{
	static int64_t s_LastUpdate = 0;
	const int64_t Now = time_get();
	const float Speed = GameClient()->GetAnimationPlaybackSpeed();
	if((Now - s_LastUpdate) / (float)time_freq() * Speed <= 1.0f / 5.0f)
		return;
	s_LastUpdate = Now;

	const vec2 Center = GameClient()->m_Camera.m_Center;
	const CScreenRect View = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f,
		0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	const ColorRGBA Color = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_BcAmbientDustColor));
	const int Amount = round_to_int(6.0f * g_Config.m_BcAmbientDustAmount / 100.0f);

	for(int i = 0; i < Amount; i++)
	{
		const float LifeSpan = random_float(4.0f, 8.0f);
		const bool Sparkle = (i % 4) == 0;

		CParticle p;
		p.SetDefault();
		p.m_Spr = Sparkle ? SPRITE_PART_SPARKLE : SPRITE_PART_BALL;
		p.m_Pos = vec2(random_float(View.m_TopLeft.x, View.m_BottomRight.x), random_float(View.m_TopLeft.y, View.m_BottomRight.y));
		p.m_Vel = vec2(random_float(-14.0f, 14.0f), random_float(-18.0f, 6.0f));
		p.m_LifeSpan = LifeSpan;
		p.m_StartSize = Sparkle ? random_float(8.0f, 16.0f) : random_float(5.0f, 14.0f);
		p.m_EndSize = 0.0f;
		p.m_Rot = random_angle();
		p.m_Rotspeed = random_float(-0.2f, 0.2f);
		p.m_Gravity = random_float(-4.0f, 2.0f);
		p.m_Friction = 1.0f;
		p.m_UseAlphaFading = true;
		p.m_StartAlpha = 0.5f;
		p.m_EndAlpha = 0.0f;
		p.m_Collides = false;
		p.m_Color = Color;
		GameClient()->m_Particles.Add(Sparkle ? CParticles::GROUP_TRAIL_EXTRA : CParticles::GROUP_PROJECTILE_TRAIL, &p, random_float(0.0f, LifeSpan));
	}
}

void CFgfWeather::OnRender()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(BcFxSuppressed(GameClient()))
		return;

	const float Time = LocalTime();
	const float Passed = std::clamp(Time - m_LastTime, 0.0f, 0.1f) * GameClient()->GetAnimationPlaybackSpeed();
	m_LastTime = Time;
	if(BcFxSuppressed(GameClient()))
		return;

	if(!g_Config.m_BcAtmosphere)
	{
		if(m_NumDrops != 0 || m_NumSplashes != 0)
			OnReset();
		return;
	}

	const int Kind = std::clamp(g_Config.m_BcWeather, 0, (int)FGF_WEATHER_SANDSTORM);
	if(Kind != m_Kind)
	{
		m_Kind = Kind;
		OnReset();
	}
	if(m_Kind == FGF_WEATHER_DUST)
	{
		AmbientDust();
		return;
	}

	if(m_Kind == FGF_WEATHER_STORM)
	{
		if(Time >= m_NextLightning)
		{
			m_LightningFlash = 0.55f;
			m_NextLightning = Time + random_float(3.5f, 8.0f);
		}
		if(m_LightningFlash > 0.0f)
		{
			m_LightningFlash = std::max(0.0f, m_LightningFlash - Passed * 2.8f);
		}
	}

	const vec2 Center = GameClient()->m_Camera.m_Center;
	const CScreenRect View = Graphics()->MapScreenToWorld(Center.x, Center.y, 100.0f, 100.0f, 100.0f,
		0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);

	Spawn(View, Passed, Time);
	Update(View, Passed, Time);
	Draw(Time);
}
