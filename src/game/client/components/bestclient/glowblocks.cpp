/* Copyright © 2026 BestProject Team */
#include "glowblocks.h"

#include <base/color.h>
#include <base/math.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <game/client/gameclient.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cmath>

void CGlowBlocks::OnRender()
{
	if(!g_Config.m_BcGlowBlocks)
		return;

	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	const int MapW = Collision()->GetWidth();
	const int MapH = Collision()->GetHeight();
	if(MapW <= 0 || MapH <= 0)
		return;

	const float Scale = 32.0f;
	CScreenRect ScreenRect = Graphics()->GetScreen();

	if(GameClient()->OptimizerFpsFogEnabled())
	{
		float HalfW = 0.0f;
		float HalfH = 0.0f;
		GameClient()->OptimizerFpsFogHalfExtents(HalfW, HalfH);
		if(HalfW > 0.0f && HalfH > 0.0f)
		{
			const vec2 Center = GameClient()->m_Camera.m_Center;
			ScreenRect.m_TopLeft.x = std::max(ScreenRect.m_TopLeft.x, Center.x - HalfW);
			ScreenRect.m_BottomRight.x = std::min(ScreenRect.m_BottomRight.x, Center.x + HalfW);
			ScreenRect.m_TopLeft.y = std::max(ScreenRect.m_TopLeft.y, Center.y - HalfH);
			ScreenRect.m_BottomRight.y = std::min(ScreenRect.m_BottomRight.y, Center.y + HalfH);
			if(ScreenRect.m_TopLeft.x >= ScreenRect.m_BottomRight.x || ScreenRect.m_TopLeft.y >= ScreenRect.m_BottomRight.y)
				return;
		}
	}

	int StartX = (int)(ScreenRect.m_TopLeft.x / Scale) - 1;
	int StartY = (int)(ScreenRect.m_TopLeft.y / Scale) - 1;
	int EndX = (int)(ScreenRect.m_BottomRight.x / Scale) + 2;
	int EndY = (int)(ScreenRect.m_BottomRight.y / Scale) + 2;

	const int MaxScale = 12;
	if(EndX - StartX > Graphics()->ScreenWidth() / MaxScale || EndY - StartY > Graphics()->ScreenHeight() / MaxScale)
	{
		const int EdgeX = (EndX - StartX) - (Graphics()->ScreenWidth() / MaxScale);
		StartX += EdgeX / 2;
		EndX -= EdgeX / 2;
		const int EdgeY = (EndY - StartY) - (Graphics()->ScreenHeight() / MaxScale);
		StartY += EdgeY / 2;
		EndY -= EdgeY / 2;
	}

	StartX = std::clamp(StartX, 0, MapW);
	StartY = std::clamp(StartY, 0, MapH);
	EndX = std::clamp(EndX, 0, MapW);
	EndY = std::clamp(EndY, 0, MapH);

	if(StartX >= EndX || StartY >= EndY)
		return;

	auto IsHookable = [&](int tx, int ty) -> bool {
		if(tx < 0 || tx >= MapW || ty < 0 || ty >= MapH)
			return false;
		const int Idx = ty * MapW + tx;
		const int FrontTile = Collision()->GetFrontTileIndex(Idx);
		if(FrontTile == TILE_NOHOOK)
			return false;
		if(FrontTile == TILE_SOLID)
			return true;
		const int GameTile = Collision()->GetTileIndex(Idx);
		if(GameTile == TILE_SOLID)
			return true;
		return false;
	};

	const float Time = (float)Client()->GlobalTime();
	// Subtle breathing pulse (amplitude +-12%)
	const float Pulse = 0.88f + 0.12f * std::sin(Time * 2.4f);

	ColorRGBA BaseColor;
	if(g_Config.m_BcGlowBlocksRainbow)
	{
		float Hue = std::fmod(Time * 0.12f, 1.0f);
		if(Hue < 0.0f)
			Hue += 1.0f;
		BaseColor = color_cast<ColorRGBA>(ColorHSLA(Hue, 0.95f, 0.60f, 1.0f));
	}
	else
	{
		BaseColor = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_BcGlowBlocksColor));
	}

	const float GlowSize = (float)std::clamp(g_Config.m_BcGlowBlocksSize, 2, 16);

	const ColorRGBA EdgeInner(BaseColor.r, BaseColor.g, BaseColor.b, 0.42f * Pulse * BaseColor.a);
	const ColorRGBA EdgeOuter(BaseColor.r, BaseColor.g, BaseColor.b, 0.0f);
	const ColorRGBA RimColor(BaseColor.r, BaseColor.g, BaseColor.b, 0.55f * Pulse * BaseColor.a);
	const ColorRGBA FillColor(BaseColor.r, BaseColor.g, BaseColor.b, 0.05f * Pulse * BaseColor.a);

	Graphics()->TextureClear();
	Graphics()->BlendAdditive();
	Graphics()->QuadsBegin();

	for(int y = StartY; y < EndY; ++y)
	{
		for(int x = StartX; x < EndX; ++x)
		{
			if(!IsHookable(x, y))
				continue;

			const bool OpenTop = !IsHookable(x, y - 1);
			const bool OpenBottom = !IsHookable(x, y + 1);
			const bool OpenLeft = !IsHookable(x - 1, y);
			const bool OpenRight = !IsHookable(x + 1, y);

			if(!OpenTop && !OpenBottom && !OpenLeft && !OpenRight)
				continue;

			const float px = (float)x * Scale;
			const float py = (float)y * Scale;

			// Soft subtle ambient fill on block face
			Graphics()->SetColor(FillColor);
			IGraphics::CQuadItem FillQuad(px, py, Scale, Scale);
			Graphics()->QuadsDrawTL(&FillQuad, 1);

			// Top exposed edge
			if(OpenTop)
			{
				Graphics()->SetColor4(EdgeOuter, EdgeOuter, EdgeInner, EdgeInner);
				IGraphics::CQuadItem Quad(px, py - GlowSize, Scale, GlowSize);
				Graphics()->QuadsDrawTL(&Quad, 1);

				Graphics()->SetColor(RimColor);
				IGraphics::CQuadItem Rim(px, py, Scale, 1.5f);
				Graphics()->QuadsDrawTL(&Rim, 1);
			}

			// Bottom exposed edge
			if(OpenBottom)
			{
				Graphics()->SetColor4(EdgeInner, EdgeInner, EdgeOuter, EdgeOuter);
				IGraphics::CQuadItem Quad(px, py + Scale, Scale, GlowSize);
				Graphics()->QuadsDrawTL(&Quad, 1);

				Graphics()->SetColor(RimColor);
				IGraphics::CQuadItem Rim(px, py + Scale - 1.5f, Scale, 1.5f);
				Graphics()->QuadsDrawTL(&Rim, 1);
			}

			// Left exposed edge
			if(OpenLeft)
			{
				Graphics()->SetColor4(EdgeOuter, EdgeInner, EdgeOuter, EdgeInner);
				IGraphics::CQuadItem Quad(px - GlowSize, py, GlowSize, Scale);
				Graphics()->QuadsDrawTL(&Quad, 1);

				Graphics()->SetColor(RimColor);
				IGraphics::CQuadItem Rim(px, py, 1.5f, Scale);
				Graphics()->QuadsDrawTL(&Rim, 1);
			}

			// Right exposed edge
			if(OpenRight)
			{
				Graphics()->SetColor4(EdgeInner, EdgeOuter, EdgeInner, EdgeOuter);
				IGraphics::CQuadItem Quad(px + Scale, py, GlowSize, Scale);
				Graphics()->QuadsDrawTL(&Quad, 1);

				Graphics()->SetColor(RimColor);
				IGraphics::CQuadItem Rim(px + Scale - 1.5f, py, 1.5f, Scale);
				Graphics()->QuadsDrawTL(&Rim, 1);
			}

			// Smooth corner rounding (no spikes, pure radial gradient falloff)
			if(OpenTop && OpenLeft)
			{
				Graphics()->SetColor4(EdgeOuter, EdgeOuter, EdgeOuter, EdgeInner);
				IGraphics::CQuadItem Corner(px - GlowSize, py - GlowSize, GlowSize, GlowSize);
				Graphics()->QuadsDrawTL(&Corner, 1);
			}
			if(OpenTop && OpenRight)
			{
				Graphics()->SetColor4(EdgeOuter, EdgeOuter, EdgeInner, EdgeOuter);
				IGraphics::CQuadItem Corner(px + Scale, py - GlowSize, GlowSize, GlowSize);
				Graphics()->QuadsDrawTL(&Corner, 1);
			}
			if(OpenBottom && OpenLeft)
			{
				Graphics()->SetColor4(EdgeOuter, EdgeInner, EdgeOuter, EdgeOuter);
				IGraphics::CQuadItem Corner(px - GlowSize, py + Scale, GlowSize, GlowSize);
				Graphics()->QuadsDrawTL(&Corner, 1);
			}
			if(OpenBottom && OpenRight)
			{
				Graphics()->SetColor4(EdgeInner, EdgeOuter, EdgeOuter, EdgeOuter);
				IGraphics::CQuadItem Corner(px + Scale, py + Scale, GlowSize, GlowSize);
				Graphics()->QuadsDrawTL(&Corner, 1);
			}
		}
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();
}
