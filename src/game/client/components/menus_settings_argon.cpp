#include "menus.h"

#include <base/math.h>
#include <base/str.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>
#include <engine/font_icons.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/settings_nav.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/key_binder.h>
#include <game/client/components/tclient/warlist.h>
#include <game/client/components/tooltips.h>
#include <game/client/gameclient.h>
#include <generated/client_data.h>
#include <game/client/animstate.h>
#include <game/client/components/skins.h>
#include <game/client/skin.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <map>

static void RenderCardRowDivider(CUIRect Row)
{
	CUIRect LineRect;
	Row.HSplitBottom(1.0f, nullptr, &LineRect);
	LineRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.04f), 0, 0.0f);
}

CUIRect CMenus::BeginArgonCard(CUIRect *pColumn, float Height, const char *pTitle, ColorRGBA TitleColor)
{
	CUIRect Card, Header;
	pColumn->HSplitTop(Height, &Card, pColumn);
	pColumn->HSplitTop(12.0f, nullptr, pColumn);

	CUIRect CardBg = Card;
	BestClientUiTheme::DrawUiBlock(&CardBg, IGraphics::CORNER_ALL, 10.0f);

	Card.Margin(8.0f, &Card);
	Card.HSplitTop(20.0f, &Header, &Card);
	TextRender()->TextColor(TitleColor);
	Ui()->DoLabel(&Header, pTitle, 13.5f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Card.HSplitTop(3.0f, nullptr, &Card);

	return Card;
}

int CMenus::GetArgonSettingsTab() const
{
	return std::clamp(g_Config.m_ClArgonSettingsTab, 0, 5);
}

void CMenus::SetArgonSettingsTab(int Tab)
{
	g_Config.m_ClArgonSettingsTab = std::clamp(Tab, 0, 5);
}

static bool IsArgonRussianUi()
{
	return g_Config.m_ClLanguagefile[0] != '\0' &&
	       (str_find_nocase(g_Config.m_ClLanguagefile, "russian") != nullptr ||
		       str_find_nocase(g_Config.m_ClLanguagefile, "ukrainian") != nullptr ||
		       str_find_nocase(g_Config.m_ClLanguagefile, "belarusian") != nullptr);
}

static const char *ArgonPickLang(const char *pRu, const char *pEn)
{
	return (!IsArgonRussianUi() && pEn && pEn[0] != '\0') ? pEn : pRu;
}

void CMenus::DoArgonCardRowToggle(
	CUIRect *pCard,
	int *pConfigVal,
	const char *pTitle,
	const char *pSubtitle,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(28.0f, &LeftText, &ControlRect);
	ControlRect.VMargin(3.0f, &ControlRect);
	ControlRect.HMargin(1.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	if(DoButton_CheckBox(pConfigVal, "", *pConfigVal, &ControlRect))
	{
		*pConfigVal ^= 1;
	}
	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pConfigVal, &Row, pTooltip);
}

void CMenus::DoArgonCardRowSlider(
	CUIRect *pCard,
	int *pConfigVal,
	int Min,
	int Max,
	const char *pTitle,
	const char *pSubtitle,
	const char *pSuffix,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(140.0f, &LeftText, &ControlRect);
	ControlRect.HMargin(3.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	char aValStr[32];
	str_format(aValStr, sizeof(aValStr), "%d%s", *pConfigVal, pSuffix);
	*pConfigVal = round_to_int(Ui()->DoScrollbarH(pConfigVal, &ControlRect, (*pConfigVal - Min) / (float)(Max - Min), nullptr, aValStr) * (Max - Min) + Min);
	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pConfigVal, &Row, pTooltip);
}

void CMenus::DoArgonCardRowEdit(
	CUIRect *pCard,
	char *pStr,
	int StrSize,
	const char *pTitle,
	const char *pSubtitle,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(160.0f, &LeftText, &ControlRect);
	ControlRect.HMargin(2.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	static std::map<void *, CLineInput> s_Inputs;
	CLineInput &Input = s_Inputs[pStr];
	Input.SetBuffer(pStr, StrSize);
	Ui()->DoEditBox(&Input, &ControlRect, 11.0f);

	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pStr, &Row, pTooltip);
}

void CMenus::DoArgonCardRowKey(
	CUIRect *pCard,
	const char *pCommand,
	const char *pTitle,
	const char *pSubtitle,
	CButtonContainer *pReaderBtn,
	CButtonContainer *pClearBtn,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(150.0f, &LeftText, &ControlRect);
	ControlRect.HMargin(2.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	CBindSlot CurrentSlot = EMPTY_BIND_SLOT;
	for(int Modifier = KeyModifier::NONE; Modifier < KeyModifier::COMBINATION_COUNT; Modifier++)
	{
		for(int KeyId = KEY_FIRST; KeyId < KEY_LAST; KeyId++)
		{
			const char *pBind = GameClient()->m_Binds.Get(KeyId, Modifier);
			if(!pBind[0])
				continue;
			if(str_comp(pBind, pCommand) == 0)
			{
				CurrentSlot = CBindSlot(KeyId, Modifier);
				break;
			}
		}
		if(CurrentSlot != EMPTY_BIND_SLOT)
			break;
	}

	const CKeyBinder::CKeyReaderResult Result = GameClient()->m_KeyBinder.DoKeyReader(pReaderBtn, pClearBtn, &ControlRect, CurrentSlot, false);
	if(!Result.m_Aborted && Result.m_Bind != CurrentSlot)
	{
		if(CurrentSlot.m_Key != KEY_UNKNOWN)
		{
			GameClient()->m_Binds.Bind(CurrentSlot.m_Key, "", false, CurrentSlot.m_ModifierMask);
		}
		if(Result.m_Bind.m_Key != KEY_UNKNOWN)
		{
			GameClient()->m_Binds.Bind(Result.m_Bind.m_Key, pCommand, false, Result.m_Bind.m_ModifierMask);
		}
	}

	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pReaderBtn, &Row, pTooltip);
}

void CMenus::DoArgonCardRowButton(
	CUIRect *pCard,
	CButtonContainer *pBtn,
	const char *pBtnLabel,
	const char *pTitle,
	const char *pSubtitle,
	const char *pCommand,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(140.0f, &LeftText, &ControlRect);
	ControlRect.HMargin(2.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	if(DoButton_Menu(pBtn, pBtnLabel, 0, &ControlRect))
	{
		Console()->ExecuteLine(pCommand, IConsole::CLIENT_ID_UNSPECIFIED);
	}
	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pBtn, &Row, pTooltip);
}

void CMenus::DoArgonKeyReader(const char *pCommand, const char *pLabel, CUIRect *pRect, CButtonContainer *pReaderBtn, CButtonContainer *pClearBtn)
{
	CUIRect LabelRect, KeyReaderRect;
	pRect->VSplitLeft(pRect->w * 0.52f, &LabelRect, &KeyReaderRect);
	Ui()->DoLabel(&LabelRect, pLabel, 11.5f, TEXTALIGN_ML);

	CBindSlot CurrentSlot = EMPTY_BIND_SLOT;
	for(int Modifier = KeyModifier::NONE; Modifier < KeyModifier::COMBINATION_COUNT; Modifier++)
	{
		for(int KeyId = KEY_FIRST; KeyId < KEY_LAST; KeyId++)
		{
			const char *pBind = GameClient()->m_Binds.Get(KeyId, Modifier);
			if(!pBind[0])
				continue;
			if(str_comp(pBind, pCommand) == 0)
			{
				CurrentSlot = CBindSlot(KeyId, Modifier);
				break;
			}
		}
		if(CurrentSlot != EMPTY_BIND_SLOT)
			break;
	}

	const CKeyBinder::CKeyReaderResult Result = GameClient()->m_KeyBinder.DoKeyReader(pReaderBtn, pClearBtn, &KeyReaderRect, CurrentSlot, false);
	if(!Result.m_Aborted && Result.m_Bind != CurrentSlot)
	{
		if(CurrentSlot.m_Key != KEY_UNKNOWN)
		{
			GameClient()->m_Binds.Bind(CurrentSlot.m_Key, "", false, CurrentSlot.m_ModifierMask);
		}
		if(Result.m_Bind.m_Key != KEY_UNKNOWN)
		{
			GameClient()->m_Binds.Bind(Result.m_Bind.m_Key, pCommand, false, Result.m_Bind.m_ModifierMask);
		}
	}
}

void CMenus::DoArgonCardRowColorPicker(
	CUIRect *pCard,
	unsigned int *pConfigVal,
	const char *pTitle,
	const char *pSubtitle,
	ColorRGBA DefaultColor,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(64.0f, &LeftText, &ControlRect);
	ControlRect.HMargin(2.0f, &ControlRect);
	ControlRect.VMargin(2.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	DoButton_ColorPicker(&ControlRect, pConfigVal, false, DefaultColor, true);

	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pConfigVal, &Row, pTooltip);
}

void CMenus::DoArgonCardRowRadio3(
	CUIRect *pCard,
	int *pConfigVal,
	const char *pTitle,
	const char *pSubtitle,
	const char *pOpt1,
	const char *pOpt2,
	const char *pOpt3,
	const char *pTooltip)
{
	CUIRect Row, LeftText, ControlRect, TitleRect, SubtitleRect;
	pCard->HSplitTop(34.0f, &Row, pCard);
	RenderCardRowDivider(Row);

	Row.Margin(4.0f, &Row);
	Row.VSplitRight(165.0f, &LeftText, &ControlRect);
	ControlRect.HMargin(2.0f, &ControlRect);

	LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, pTitle, 11.5f, TEXTALIGN_ML);

	TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
	Ui()->DoLabel(&SubtitleRect, ArgonPickLang(pSubtitle, pTooltip), 9.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	CUIRect Btn1, Btn2, Btn3;
	ControlRect.VSplitLeft(ControlRect.w / 3.0f, &Btn1, &ControlRect);
	ControlRect.VSplitLeft(ControlRect.w * 0.5f, &Btn2, &Btn3);
	Btn1.HMargin(2.0f, &Btn1);
	Btn2.HMargin(2.0f, &Btn2);
	Btn3.HMargin(2.0f, &Btn3);

	static CButtonContainer s_Btn1, s_Btn2, s_Btn3;
	if(DoButton_Menu(&s_Btn1, pOpt1, *pConfigVal == 0, &Btn1, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
		*pConfigVal = 0;
	if(DoButton_Menu(&s_Btn2, pOpt2, *pConfigVal == 1, &Btn2, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
		*pConfigVal = 1;
	if(DoButton_Menu(&s_Btn3, pOpt3, *pConfigVal == 2, &Btn3, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
		*pConfigVal = 2;

	if(pTooltip)
		GameClient()->m_Tooltips.DoToolTip(pConfigVal, &Row, pTooltip);
}

void CMenus::DoArgonWeaponHeader(CUIRect *pCard, int Weapon, const char *pName, const char *pDesc)
{
	CUIRect HeaderRect, SpriteBox, InfoBox, NameRect, DescRect;
	pCard->HSplitTop(36.0f, &HeaderRect, pCard);
	pCard->HSplitTop(4.0f, nullptr, pCard);

	HeaderRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.05f), IGraphics::CORNER_ALL, 6.0f);
	CUIRect AccentBar;
	HeaderRect.VSplitLeft(3.5f, &AccentBar, &HeaderRect);
	AccentBar.Draw(ColorRGBA(0.3f, 0.85f, 1.0f, 0.9f), IGraphics::CORNER_L, 6.0f);

	HeaderRect.Margin(4.0f, &HeaderRect);
	HeaderRect.VSplitLeft(34.0f, &SpriteBox, &InfoBox);
	InfoBox.VSplitLeft(6.0f, nullptr, &InfoBox);

	// Container background for weapon sprite preview
	SpriteBox.Draw(ColorRGBA(0.06f, 0.10f, 0.15f, 0.70f), IGraphics::CORNER_ALL, 4.0f);

	IGraphics::CTextureHandle WeaponTex;
	int SpriteId = SPRITE_HOOK_HEAD;
	if(Weapon >= 0 && Weapon < NUM_WEAPONS)
	{
		WeaponTex = GameClient()->m_GameSkin.m_aSpriteWeapons[Weapon];
		switch(Weapon)
		{
		case WEAPON_HAMMER: SpriteId = SPRITE_WEAPON_HAMMER_BODY; break;
		case WEAPON_GUN: SpriteId = SPRITE_WEAPON_GUN_BODY; break;
		case WEAPON_SHOTGUN: SpriteId = SPRITE_WEAPON_SHOTGUN_BODY; break;
		case WEAPON_GRENADE: SpriteId = SPRITE_WEAPON_GRENADE_BODY; break;
		case WEAPON_LASER: SpriteId = SPRITE_WEAPON_LASER_BODY; break;
		case WEAPON_NINJA: SpriteId = SPRITE_WEAPON_NINJA_BODY; break;
		default: SpriteId = SPRITE_WEAPON_GUN_BODY; break;
		}
	}
	else
	{
		WeaponTex = GameClient()->m_GameSkin.m_SpriteHookHead;
		SpriteId = SPRITE_HOOK_HEAD;
	}

	if(WeaponTex.IsValid())
	{
		float ScaleX = 1.0f, ScaleY = 1.0f;
		Graphics()->GetSpriteScale(SpriteId, ScaleX, ScaleY);
		float Aspect = (ScaleX > 0.001f && ScaleY > 0.001f) ? (ScaleX / ScaleY) : 1.0f;
		float BoxH = SpriteBox.h * 0.80f;
		float BoxW = BoxH * Aspect;
		if(BoxW > SpriteBox.w * 0.90f)
		{
			BoxW = SpriteBox.w * 0.90f;
			BoxH = BoxW / Aspect;
		}
		float DrawX = SpriteBox.x + (SpriteBox.w - BoxW) * 0.5f;
		float DrawY = SpriteBox.y + (SpriteBox.h - BoxH) * 0.5f;

		Graphics()->WrapClamp();
		Graphics()->TextureSet(WeaponTex);
		Graphics()->SelectSprite(SpriteId);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
		Graphics()->QuadsSetSubset(0, 0, 1, 1);
		IGraphics::CQuadItem Quad(DrawX, DrawY, BoxW, BoxH);
		Graphics()->QuadsDrawTL(&Quad, 1);
		Graphics()->QuadsEnd();
		Graphics()->WrapNormal();
	}

	InfoBox.HSplitTop(15.0f, &NameRect, &DescRect);
	TextRender()->TextColor(0.35f, 0.88f, 1.0f, 1.0f);
	Ui()->DoLabel(&NameRect, pName, 12.0f, TEXTALIGN_ML);
	TextRender()->TextColor(0.65f, 0.68f, 0.72f, 1.0f);
	Ui()->DoLabel(&DescRect, pDesc, 9.5f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
}

void CMenus::DoArgonCosmeticsPreview(CUIRect *pCard)
{
	CUIRect PreviewBox;
	pCard->HSplitTop(140.0f, &PreviewBox, pCard);
	pCard->HSplitTop(6.0f, nullptr, pCard);

	// Cyber dark glass background
	PreviewBox.Draw(ColorRGBA(0.04f, 0.07f, 0.11f, 0.75f), IGraphics::CORNER_ALL, 8.0f);

	// Cyan accent bar
	CUIRect TopBar;
	PreviewBox.HSplitTop(2.0f, &TopBar, nullptr);
	TopBar.Draw(ColorRGBA(0.2f, 0.85f, 1.0f, 0.6f), IGraphics::CORNER_T, 8.0f);

	// Title / Badge in top-left
	CUIRect HeaderArea;
	PreviewBox.Margin(6.0f, &HeaderArea);
	CUIRect TitleLabel;
	HeaderArea.HSplitTop(14.0f, &TitleLabel, nullptr);
	TextRender()->TextColor(0.3f, 0.85f, 1.0f, 0.9f);
	Ui()->DoLabel(&TitleLabel, "LIVE COSMETICS SHOWCASE", 10.0f, TEXTALIGN_TL);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	// Center platform position
	const vec2 TeePos = vec2(PreviewBox.x + PreviewBox.w * 0.5f, PreviewBox.y + PreviewBox.h * 0.52f);

	// Tech platform ring
	Graphics()->TextureClear();
	Graphics()->QuadsBegin();
	Graphics()->SetColor(ColorRGBA(0.15f, 0.45f, 0.65f, 0.22f));
	Graphics()->DrawCircle(TeePos.x, TeePos.y + 22.0f, 34.0f, 24);
	Graphics()->SetColor(ColorRGBA(0.25f, 0.75f, 1.0f, 0.40f));
	Graphics()->DrawCircle(TeePos.x, TeePos.y + 22.0f, 20.0f, 18);
	Graphics()->QuadsEnd();

	// Calculate aim direction towards mouse cursor
	vec2 Delta = Ui()->MousePos() - TeePos;
	float Dist = length(Delta);
	vec2 Dir = (Dist > 1.0f) ? normalize(Delta) : vec2(1.0f, 0.0f);

	// Prepare Tee render info
	CTeeRenderInfo OwnSkinInfo;
	const CSkin *pDefaultSkin = GameClient()->m_Skins.Find("default");
	const CSkins::CSkinContainer *pOwnSkinContainer = GameClient()->m_Skins.FindContainerOrNullptr(g_Config.m_ClPlayerSkin[0] == '\0' ? "default" : g_Config.m_ClPlayerSkin);
	OwnSkinInfo.Apply(pOwnSkinContainer == nullptr || pOwnSkinContainer->Skin() == nullptr ? pDefaultSkin : pOwnSkinContainer->Skin().get());
	OwnSkinInfo.ApplyColors(g_Config.m_ClPlayerUseCustomColor, g_Config.m_ClPlayerColorBody, g_Config.m_ClPlayerColorFeet);
	OwnSkinInfo.m_Size = 56.0f;

	const float PreviewScale = 1.0f;
	const float Alpha = 1.0f;
	const int ClientId = -2; // Signal for self preview

	// 1. Behind Tee Layer
	GameClient()->m_Argon.RenderTeeGlow(TeePos, ClientId, Alpha);
	GameClient()->m_Argon.RenderTeeWings(TeePos, Dir, ClientId, Alpha);
	GameClient()->m_Argon.RenderTeeLaserWings(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeKatana(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeTail(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeOrbiters(TeePos, Dir, ClientId, Alpha, PreviewScale, false);

	// 2. Tee Body & Eyes
	RenderTools()->RenderTee(CAnimState::GetIdle(), &OwnSkinInfo, EMOTE_NORMAL, Dir, TeePos);

	// 3. In-Front / On-Top Layer
	GameClient()->m_Argon.RenderTeeBreasts(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeChinaHat(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeHalo(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeHorns(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeCrown(TeePos, Dir, ClientId, Alpha, PreviewScale);
	GameClient()->m_Argon.RenderTeeOrbiters(TeePos, Dir, ClientId, Alpha, PreviewScale, true);

	// Interactive hint
	CUIRect BottomHint;
	PreviewBox.HSplitBottom(14.0f, nullptr, &BottomHint);
	TextRender()->TextColor(0.50f, 0.55f, 0.65f, 0.85f);
	Ui()->DoLabel(&BottomHint, "Rotate with cursor to preview 360° back & front", 9.0f, TEXTALIGN_MC);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
}

void CMenus::RenderSettingsArgon(CUIRect MainView)
{
	CUIRect Header;

	// Top Title Header
	MainView.HSplitTop(30.0f, &Header, &MainView);
	CUIRect TitleRect, TopButtons, SearchButton, OptButton;
	Header.VSplitRight(390.0f, &TitleRect, &TopButtons);
	TopButtons.VSplitLeft(160.0f, &SearchButton, &OptButton);
	OptButton.VSplitLeft(10.0f, nullptr, &OptButton);

	TextRender()->TextColor(0.3f, 0.85f, 1.0f, 1.0f);
	Ui()->DoLabel(&TitleRect, "Argon Client", 24.0f, TEXTALIGN_ML);
	TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

	static CButtonContainer s_SearchBtn;
	if(DoButton_Menu(&s_SearchBtn, "🔍 Search (Ctrl+F)", 0, &SearchButton))
	{
		BestClientSettingsSearch::OpenSearch(this, Ui(), GameClient());
	}
	GameClient()->m_Tooltips.DoToolTip(&s_SearchBtn, &SearchButton, "Quick search for any setting, feature, or aimbot option in the client (or press Ctrl+F).");

	static CButtonContainer s_OptBtn;
	if(DoButton_Menu(&s_OptBtn, "⚡ Max Smoothness & FPS", 0, &OptButton))
	{
		Console()->ExecuteLine("argon_optimize", IConsole::CLIENT_ID_UNSPECIFIED);
	}
	GameClient()->m_Tooltips.DoToolTip(&s_OptBtn, &OptButton, "Applies competitive ultra-smooth 1ms timer, antiping smoothing, sub-tick aiming, and uncapped low-latency rendering profile.");

	MainView.HSplitTop(8.0f, nullptr, &MainView);

	// Horizontal Tab Bar if using top-bar style navigation
	if(!BestClientUiTheme::IsNewTabOption())
	{
		static CButtonContainer s_aArgonTabs[6];
		const char *apTabNames[6] = {
			"Protection",
			"Combat",
			"Visuals",
			"Automation",
			"TAS",
			"Info",
		};
		CUIRect TabBar, TabButton;
		MainView.HSplitTop(24.0f, &TabBar, &MainView);
		const float TabWidth = TabBar.w / 6.0f;
		for(int i = 0; i < 6; ++i)
		{
			TabBar.VSplitLeft(TabWidth, &TabButton, &TabBar);
			const int Corners = i == 0 ? IGraphics::CORNER_L : (i == 5 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
			if(DoButton_MenuTab(&s_aArgonTabs[i], apTabNames[i], GetArgonSettingsTab() == i, &TabButton, Corners, nullptr, nullptr, nullptr, nullptr, 4.0f))
			{
				SetArgonSettingsTab(i);
			}
		}
		MainView.HSplitTop(10.0f, nullptr, &MainView);
	}

	switch(GetArgonSettingsTab())
	{
	case 1:
		RenderSettingsArgonCombat(MainView);
		break;
	case 2:
		RenderSettingsArgonVisuals(MainView);
		break;
	case 3:
		RenderSettingsArgonAutomation(MainView);
		break;
	case 4:
		RenderSettingsArgonTAS(MainView);
		break;
	case 5:
		RenderSettingsArgonInfo(MainView);
		break;
	default:
		RenderSettingsArgonProtection(MainView);
		break;
	}
}

void CMenus::RenderSettingsArgonProtection(CUIRect MainView)
{
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 50.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);
	BestClientSettingsSearch::SetActiveScrollRegion(&s_ScrollRegion);

	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float ScrollContentX = MainView.x;
	const float ScrollContentW = MainView.w;

	const float MarginBetweenViews = 20.0f;
	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(3.0f, nullptr, &LeftView);
	RightView.VSplitRight(3.0f, &RightView, nullptr);

	CUIRect LeftColumn = LeftView;
	LeftColumn.HSplitTop(6.0f, nullptr, &LeftColumn);

	// Card 1: Auto Unfreeze & Aled (10 rows -> 379px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 379.0f, "Auto Unfreeze & Aled (Physics Protection)");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoUnfreeze, "Master Auto Unfreeze", "Автоматический анфриз напарника лазером и молотом.", "Master toggle for Argon Client auto unfreeze automation.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonSelfAutoUnfreeze, "Self Auto Unfreeze", "Расчёт рикошета лазера при прыжках через фриз и аледах.", "Simulates exact trajectory and fires laser ricochet so it arrives the moment you cross out of freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoAled, "Auto Aled", "Спасение напарника молотом за 1 пиксель до линии фриза.", "Automatically equips hammer and boosts partner upwards right before hitting a 1-line freeze pit.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAvoidFreeze, "Avoid Freeze Protection", "Тормозит у края фриза и компенсирует тягу, когда держишь игрока хуком.", "Brakes at freeze edges and compensates for the pull when hooking another tee.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAvoidFreezeStartIgnore, "Ignore Freeze Near Start", "Разрешать шаг во фриз возле стартовой зоны спидрана.", "Allows entering freeze within N tiles of speedrun start line.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoUnfreezePredTicks, 10, 50, "Unfreeze Prediction Ticks", "Глубина тиков предсказания физики траектории.", " ticks", "Physics simulation lookahead ticks for calculating freeze exit and ricochet angle.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoUnfreezeFriends, "Auto Unfreeze Friends", "Сайлент анфриз друзей из списка DDNet лазером.", "Automatically unfreezes DDNet friends using Laser with silent aimbot.");

		static CButtonContainer s_BtnReaderAledKey, s_BtnClearAledKey;
		DoArgonCardRowKey(&Card, "+argon_auto_aled", "Auto Aled Key", "Клавиша для принудительного спасения напарника молотом.", &s_BtnReaderAledKey, &s_BtnClearAledKey, "Hold key to perform Auto Aled rescue.");

		static CButtonContainer s_BtnReaderSelfKey, s_BtnClearSelfKey;
		DoArgonCardRowKey(&Card, "+argon_self_unfreeze", "Self Unfreeze Key", "Клавиша принудительного селф-анфриза.", &s_BtnReaderSelfKey, &s_BtnClearSelfKey, "Hold key for manual Self Auto Unfreeze.");

		static CButtonContainer s_BtnReaderAvoidKey, s_BtnClearAvoidKey;
		DoArgonCardRowKey(&Card, "+argon_avoid_freeze", "Avoid Freeze Key", "Клавиша удержания защиты от фриза.", &s_BtnReaderAvoidKey, &s_BtnClearAvoidKey, "Hold key to activate Avoid Freeze protection.");
	}

	// Card 2: Dummy & Team Assists (5 rows -> 209px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 209.0f, "Dummy & Team Assists");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoUnfreezeDummy, "Dummy Unfreeze Assist", "Дамми помогает анфризить основу и никогда не стреляет впустую.", "Assists with unfreezing between player and dummy. Will NEVER shoot if target is not in freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonMainAssistDummy, "Main Tee Assists Dummy", "Основа помогает анфризить дамми при необходимости.", "When disabled (default), your main player never gets hijacked to unfreeze dummy — only dummy assists you.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyAssistMove, "Dummy Walk & Jump Assist", "Дамми подходит для получения угла обзора для анфриза.", "Dummy walks or jumps to get line of sight/range to unfreeze you, and immediately stops when safe.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyAssistHook, "Dummy Hook Save", "Дамми вытягивает основу из ям и опасных мест.", "Dummy reels you out of freeze traps or deep gaps.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyAutoReset, "Dummy Auto Reset", "Авто-сброс дамми при застревании во фризе на 10+ секунд.", "Resets dummy if stuck in freeze.");
	}

	const float LeftColumnEndY = LeftColumn.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(6.0f, nullptr, &RightColumn);

	// Card 3: Hazard Protection & Precision Steps (8 rows -> 311px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 311.0f, "Hazard Protection & Precision Steps");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonKillOnFreeze, "Kill on Freeze", "Убивает персонажа, как только тот замёрз.", "Automatically executes character upon freezing.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonKillOnFreezeDelay, 0, 3000, "Kill on Freeze Delay", "Задержка перед автоубийством.", " ms", "Delay before auto-kill in milliseconds.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonSafeWalk, "Safe Walk", "Не даёт сойти с края при ходьбе.", "Prevents walking off ledge boundaries.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonQuickStop, "Quick Stop", "Гасит инерцию сразу после отпускания клавиш.", "Cancels horizontal velocity immediately upon key release.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonQuickStopGroundOnly, "Quick Stop: Ground Only", "Тормозить только на земле.", "Only apply inertia cancellation when grounded.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPixelWalk, "Pixel Walk", "Двигает тишку крошечными шагами.", "Micro-steps movement for sub-pixel precision.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonPixelWalkSpeed, 1, 50, "Pixel Walk Speed", "Сколько шагов в секунду.", " /s", "Steps frequency per second.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoJumpSave, "Auto Jump Save", "Прыгает сам, чтобы спасти тебя от заморозки.", "Jumps automatically when falling towards freeze hazard.");
	}

	// Card 4: Rocketgun Save (4 rows -> 175px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 175.0f, "Rocketgun Save (Blast Boost Protection)");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonRocketSave, "Auto Rocketgun Save (Self)", "Авто-выстрел гранатой под себя для взрывного спасения.", "Automatically shoots grenade beneath you into ground/walls to blast you up when falling or near freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonRocketSaveDummy, "Auto Rocketgun Save (Dummy)", "Дамми стреляет гранатой под основу при опасности.", "Dummy shoots grenade right under you to blast you upwards into safety if you are falling or frozen.");

		static CButtonContainer s_BtnReaderRocketKey, s_BtnClearRocketKey;
		DoArgonCardRowKey(&Card, "+argon_rocket_save", "Rocket Save Key", "Клавиша выстрела гранатой под себя.", &s_BtnReaderRocketKey, &s_BtnClearRocketKey, "Hold or press to blast-jump with grenade.");

		static CButtonContainer s_BtnReaderDummyRocketKey, s_BtnClearDummyRocketKey;
		DoArgonCardRowKey(&Card, "+argon_dummy_rocket_save", "Dummy Rocket Key", "Клавиша выстрела гранатой дамми под основу.", &s_BtnReaderDummyRocketKey, &s_BtnClearDummyRocketKey, "Commands dummy to blast grenade under you.");
	}

	const float RightColumnEndY = RightColumn.y;

	CUIRect ScrollContentRect;
	ScrollContentRect.x = ScrollContentX;
	ScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + 20.0f;
	ScrollContentRect.w = ScrollContentW;
	ScrollContentRect.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollContentRect);

	BestClientSettingsSearch::ClearActiveScrollRegion(&s_ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsArgonCombat(CUIRect MainView)
{
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 50.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);
	BestClientSettingsSearch::SetActiveScrollRegion(&s_ScrollRegion);

	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float ScrollContentX = MainView.x;
	const float ScrollContentW = MainView.w;

	const float MarginBetweenViews = 20.0f;
	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(3.0f, nullptr, &LeftView);
	RightView.VSplitRight(3.0f, &RightView, nullptr);

	CUIRect LeftColumn = LeftView;
	LeftColumn.HSplitTop(6.0f, nullptr, &LeftColumn);

	// Card 1: Master Aimbot & Tracking (10 rows -> 379px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 379.0f, "Master Aimbot & Target Tracking");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbot, "Master Aimbot", "Основной переключатель аимбота.", "Master toggle for Argon Aimbot.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotSilent, "Global Silent Aim", "Выстрелы летят в цель без движения курсора на экране.", "Silently sends aim angles in network packets without moving your screen view.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotWallCheck, "Wall Check (Line-of-Sight)", "Стрелять только при прямой видимости без стен.", "Only targets players that have clear line-of-sight without solid blocks.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotPrioritizeWar, "Prioritize War Enemies", "Приоритетный захват врагов из Вар-листа.", "Always targets players from the War list first when multiple targets are in range.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotIgnoreFriends, "Ignore Friends", "Не атаковать и не таргетить друзей из списка DDNet.", "Prevents aimbot and blocker from targeting players marked as DDNet friends.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonShowAimFov, "Show Aim FOV Cone", "Отображать сектор обзора FOV активного оружия на карте.", "Draws visual FOV angle arc or circle around player matching current weapon.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonShowAimFovColor, "FOV Visualizer Color", "Цвет линий и сектора FOV в палитре цветов.", ColorRGBA(0.2f, 0.85f, 1.0f, 0.75f), "Color for FOV visualizer overlay.");

		static CButtonContainer s_BtnReaderAimbotHold, s_BtnClearAimbotHold;
		DoArgonCardRowKey(&Card, "+argon_aimbot", "Aimbot Hold Key", "Клавиша удержания аимбота.", &s_BtnReaderAimbotHold, &s_BtnClearAimbotHold, "Hold key to activate aimbot lock.");

		static CButtonContainer s_BtnReaderAimbotTgl, s_BtnClearAimbotTgl;
		DoArgonCardRowKey(&Card, "argon_aimbot", "Aimbot Toggle Key", "Клавиша переключения аимбота.", &s_BtnReaderAimbotTgl, &s_BtnClearAimbotTgl, "Toggle aimbot on and off.");

		static CButtonContainer s_BtnReaderSilentTgl, s_BtnClearSilentTgl;
		DoArgonCardRowKey(&Card, "argon_toggle_silentaim", "Toggle Silent Aim Key", "Быстрое переключение сайлент-режима.", &s_BtnReaderSilentTgl, &s_BtnClearSilentTgl, "Toggle silent aimbot mode.");
	}

	// Card 2: Combat Movement & Hook (20 rows -> 719px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 719.0f, "Combat Movement & Hook Controls");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonGhostMove, "Ghost Move", "Делает движение рваным и трудным для предсказания.", "Erratic pulsed movement making tracking unpredictable.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonGhostMoveMode, 0, 2, "Ghost Move Mode", "Режим: случайный (0), зигзаг (1) или круг (2).", "", "Mode: 0=Random, 1=Zigzag, 2=Circle.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonGhostMoveSpeed, 1, 50, "Ghost Move Speed", "Скорость пульсации движения.", "", "Ghost move speed multiplier.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonGhostMoveRadius, 20, 500, "Ghost Move Radius", "Радиус кругового или зигзаг движения.", " px", "Ghost move circle radius in pixels.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonGhostMoveDir, "Ghost Move: Direction", "Пульсирует направление движения.", "Pulses movement directions.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonGhostMoveJump, "Ghost Move: Jump", "Пульсирует прыжок.", "Pulses jump action.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonGhostMoveHook, "Ghost Move: Hook", "Пульсирует хук.", "Pulses hook action.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHookClosest, "Hook Closest", "Наводит хук на ближайшего игрока.", "Locks hook towards closest reachable non-friend player.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonHookClosestRadius, 100, 1500, "Hook Search Radius", "Радиус поиска цели для хука.", " px", "Search radius for hook closest.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonHookClosestDelay, 0, 1000, "Hook Delay", "Задержка перед броском хука.", " ms", "Delay before hook strike in milliseconds.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHookClosestIgnoreFriends, "Hook Ignore Friends", "Не хукать игроков из списка друзей.", "Do not target friends with hook closest.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHookClosestFilterUnhookable, "Filter Unhookable", "Игнорировать игроков с иммунитетом к хуку.", "Ignore hook-immune targets.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoRehook, "Auto Rehook", "Перецепляет хук, чтобы держать игрока без разрыва.", "Re-latches hook before 1.25s break timeout for infinite hook lock.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoRehookDist, 50, 800, "Rehook Distance", "Дистанция удержания при рехуке.", " px", "Target distance threshold in pixels.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoRehookMode, 0, 1, "Rehook Mode", "Режим: сброс (0) или продолжение (1).", "", "Rehook mode: 0=Reset, 1=Continue.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBalanceBot, "Balance Bot", "Сам подстраивается под ближайшего игрока.", "Maintains position relative to target player.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBalanceBotRange, 50, 1500, "Balance Bot Range", "Радиус поиска игрока.", " px", "Detection radius for Balance Bot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBalanceBotOffset, -200, 200, "Balance Bot Offset", "Мёртвая зона по горизонтали.", " px", "Horizontal target offset in pixels.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBalanceBotBelow, "Balance Bot: Below", "Разрешает цели выше тебя.", "Allows targets above you.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBalanceBotAbove, "Balance Bot: Above", "Разрешает цели ниже тебя.", "Allows targets below you.");
	}

	const float LeftColumnEndY = LeftColumn.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(6.0f, nullptr, &RightColumn);

	// Card 3: Weapons Aimbot & Visualizers (24 rows + 6 visual headers -> 1095px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 1095.0f, "Weapon Aimbot Configuration");
		// Hammer
		DoArgonWeaponHeader(&Card, WEAPON_HAMMER, "Hammer", "Melee close-combat aimbot & freeze knockback");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotHammer, "Hammer Aimbot", "Авто-наведение молотом на цели вблизи.", "Enable aimbot for hammer.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotHammerSilent, "Hammer Silent Aim", "Сайлент наведение для молота.", "Silent aim for hammer.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotHammerRange, 40, 400, "Hammer Reach", "Дистанция захвата молотом.", " px", "Max range for hammer aimbot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotHammerFov, 10, 360, "Hammer FOV", "Угол обзора для молота.", "°", "FOV angle for hammer aimbot.");

		// Gun
		DoArgonWeaponHeader(&Card, WEAPON_GUN, "Gun / Pistol", "Ballistic intercept prediction & bullet lead");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotGun, "Gun / Pistol Aimbot", "Авто-наведение пистолетом с упреждением.", "Enable aimbot for pistol/gun.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotGunSilent, "Gun Silent Aim", "Сайлент наведение для пистолета.", "Silent aim for gun.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotGunRange, 100, 2000, "Gun Max Range", "Максимальная дистанция стрельбы пистолета.", " px", "Max range for pistol/gun aimbot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotGunFov, 10, 360, "Gun FOV", "Угол обзора для пистолета.", "°", "FOV angle for pistol aimbot.");

		// Shotgun
		DoArgonWeaponHeader(&Card, WEAPON_SHOTGUN, "Shotgun", "Multi-pellet burst tracking & wall bounce");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotShotgun, "Shotgun Aimbot", "Авто-наведение дробовиком.", "Enable aimbot for shotgun.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotShotgunSilent, "Shotgun Silent Aim", "Сайлент наведение для дробовика.", "Silent aim for shotgun.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotShotgunRange, 100, 2000, "Shotgun Max Range", "Максимальная дистанция стрельбы дробовика.", " px", "Max range for shotgun aimbot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotShotgunFov, 10, 360, "Shotgun FOV", "Угол обзора для дробовика.", "°", "FOV angle for shotgun aimbot.");

		// Grenade
		DoArgonWeaponHeader(&Card, WEAPON_GRENADE, "Grenade Launcher", "Curved ballistic trajectory & ricochet lead");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotGrenade, "Grenade Launcher Aimbot", "Авто-наведение гранатомётом с учётом баллистики.", "Enable aimbot for grenade launcher.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotGrenadeSilent, "Grenade Silent Aim", "Сайлент наведение для гранатомёта.", "Silent aim for grenade launcher.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotGrenadeRange, 100, 2500, "Grenade Max Range", "Максимальная дистанция стрельбы гранатомёта.", " px", "Max range for grenade launcher aimbot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotGrenadeFov, 10, 360, "Grenade FOV", "Угол обзора для гранатомёта.", "°", "FOV angle for grenade launcher aimbot.");

		// Laser
		DoArgonWeaponHeader(&Card, WEAPON_LASER, "Laser / Rifle", "Instant hitscan beam & mirror wall ricochets");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotLaser, "Laser / Rifle Aimbot", "Мгновенное наведение лазером / винтовкой.", "Enable aimbot for laser/rifle.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotLaserSilent, "Laser Silent Aim", "Сайлент наведение для лазера.", "Silent aim for laser/rifle.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotLaserRange, 100, 2500, "Laser Max Reach", "Максимальная дистанция лазера.", " px", "Max range for laser/rifle aimbot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotLaserFov, 10, 360, "Laser FOV", "Угол обзора для лазера.", "°", "FOV angle for laser aimbot.");

		// Hook
		DoArgonWeaponHeader(&Card, -1, "Hook", "Dynamic distance grapple lock & player drag");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotHook, "Hook Aimbot", "Автоматическое наведение хука на цели.", "Enable aimbot for hook.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotHookSilent, "Hook Silent Aim", "Сайлент наведение хука.", "Silent aim for hook.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotHookRange, 50, 1000, "Hook Max Reach", "Максимальная дальность хука.", " px", "Max range for hook aimbot.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAimbotHookFov, 10, 360, "Hook FOV", "Угол обзора для хука.", "°", "FOV angle for hook aimbot.");
	}

	// Card 4: Blocker Bot & Bodyguard
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 867.0f, "Blocker Bot & Bodyguard Defense");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyBlocker, "Dummy Blocker Bot", "Дамми играет через DDNet-AI. Команды в чате — !ai dummy where и !ai dummy stats.", "Runs DDNet-AI on the dummy. Use !ai dummy where and !ai dummy stats in chat.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockBot, "Main Player Blocker Bot", "DDNet-AI управляет основой. Команда !ai help покажет список команд.", "Runs DDNet-AI on the active tee. Use !ai help to list the local commands.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAiThirdBot, "3rd Bot (Direct UDP)", "Запускает 3-го бота на текущий сервер (макс. 3 игрока с одного IP). Управление в чате: !ai 3 where / !ai 3 wb left / !ai 3 target <ник> / !ai 3 stop.", "Spawns a 3rd DDNet-AI bot on the current server (max 3 per IP). Control via !ai 3 <cmd>.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAiThirdMode, 0, 4, "3rd Bot Mode", "Режим 3-го бота: 0=Guard, 1=Вся карта, 2=Левое ВБ, 3=Правое ВБ, 4=Авто ВБ (ник: cl_argon_ai_third_name).", "", "3rd bot mode: 0=Guard, 1=Full Map Fight, 2=Left WB, 3=Right WB, 4=Auto WB.");
		{
			CUIRect Row, Title, Buttons, Stable, Experimental;
			Card.HSplitTop(34.0f, &Row, &Card);
			RenderCardRowDivider(Row);
			Row.Margin(4.0f, &Row);
			Row.VSplitRight(164.0f, &Title, &Buttons);
			Buttons.VMargin(2.0f, &Buttons);
			Buttons.VSplitLeft(65.0f, &Stable, &Experimental);
			Ui()->DoLabel(&Title, "DDNet-AI Version", 11.5f, TEXTALIGN_ML);
			static CButtonContainer s_Stable, s_Experimental;
			if(DoButton_Menu(&s_Stable, "Stable", !g_Config.m_ClArgonAiExperimental, &Stable, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
				g_Config.m_ClArgonAiExperimental = 0;
			if(DoButton_Menu(&s_Experimental, "Experimental", g_Config.m_ClArgonAiExperimental, &Experimental, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
				g_Config.m_ClArgonAiExperimental = 1;
			GameClient()->m_Tooltips.DoToolTip(&s_Experimental, &Row, ArgonPickLang("Stable — обычный DDNet-AI. Experimental — дополнительный расчёт боя у фриза. Версия общая для основы и дамми.", "Stable — standard DDNet-AI. Experimental — extra combat search near freeze. Shared by main and dummy."));
		}
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAiFinishBlock, "Finish Block Target", "Дожимает заблокированную цель до полного фриза, не переключаясь на других игроков (кроме защиты от чужого хука).", "Stays committed to finishing the current target into freeze instead of switching mid-block (still defends against third-party hooks).");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAiMode, 0, 4, "DDNet-AI Mode", "0=Bodyguard, 1=Вся карта, 2=Левое ВБ, 3=Правое ВБ, 4=Авто ВБ (также !wb left/right/auto, !roam, !guard).", "", "0=Bodyguard, 1=Full Map Fight, 2=Left WB, 3=Right WB, 4=Auto WB.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAiStrong, "DDNet-AI Strong (1v1)", "Расширенный поиск DDNet-AI с расчётом бросков, раскачки и хука.", "DDNet-AI Strong search with throw lines, wall swings and hook planning.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAiAutoRespawn, "DDNet-AI Auto Respawn", "Авто-респавн (+ /kill fallback) при фризе, дип-фризе или застревании на пути к ВБ (основа + дамми).", "Automatically respawns (with /kill fallback) when frozen, deep-frozen, or stuck on route to WB.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAiRespawnSec, 1, 20, "Auto Respawn Delay", "Через сколько секунд во фризе бот делает респавн.", " s", "Seconds frozen before triggering auto respawn.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAiHammerHelper, "Hammer Helper (Aled)", "Алед молотком: бот расфриживает и выбивает напарника от края фриза при переходе на ВБ или в бою.", "Bot Hammer Helper (Aled): unfreezes or knocks partner out of freeze with hammer.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonDummyBlockerRadius, 200, 3000, "Blocker Radius", "Дистанция обнаружения и защиты.", " px", "Detection radius for dummy blocker in game units.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBlockPriority, 0, 2, "Target Priority", "Приоритет: ближайший (0), минимум HP (1), прицел (2).", "", "Target selection priority.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockAutoHammer, "Auto Hammer", "Автоматические удары молотом по заблокированному врагу.", "Auto hammer target in blocker mode.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockSpinHammer, "Spin Hammer", "Вращение молотом вокруг себя при блокировке.", "Spin hammer around while blocking.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockFastHammer, "Fast Hammer", "Максимальная скорость ударов молотом.", "Fastest possible hammer strike frequency.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockNoHammerUnfreeze, "No Unfreeze Hammer", "Запрет бить молотом замороженных и падающих врагов.", "Prevents accidental unfreezing of enemies.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockTeamwork, "Cooperative Duo Teamwork", "Командная работа: основа + дамми зажимают врага в клещи.", "Synchronizes Main and Dummy blockers for pincer positions and double hook.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockLearning, "Adaptive Block Learning", "Самообучение: бот смотрит бои на карте и учится закидывать во фриз.", "Learns successful freeze throw patterns in real time.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBodyguard, "Bodyguard Bot", "Дамми неотступно следует рядом и закрывает тебя телом.", "Bodyguard bot follows and shields main tee.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBodyguardDistance, 50, 800, "Guard Distance", "Дистанция следования телохранителя.", " px", "Follow distance for bodyguard.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBodyguardMode, 0, 2, "Protect Mode", "Режим: пассивный (0), защита (1), агрессивный (2).", "", "Protection mode: 0=Passive, 1=Defensive, 2=Aggressive.");

		static CButtonContainer s_BtnReaderMainBlockHold, s_BtnClearMainBlockHold;
		DoArgonCardRowKey(&Card, "+argon_block_bot", "Main Blocker Key", "Клавиша удержания бота-блокера основы.", &s_BtnReaderMainBlockHold, &s_BtnClearMainBlockHold, "Hold key to activate blocker bot on main player.");

		static CButtonContainer s_BtnReaderDummyBlockHold, s_BtnClearDummyBlockHold;
		DoArgonCardRowKey(&Card, "+argon_dummy_blocker", "Dummy Blocker Key", "Клавиша удержания режима телохранителя.", &s_BtnReaderDummyBlockHold, &s_BtnClearDummyBlockHold, "Hold key to activate dummy blocker combat.");
	}

	// Card 5: Block PvP Assist (Copy Love Box) (11 rows -> 439px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 439.0f, "Block PvP Assist (Copy Love Box)");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockKillHammer, "Auto Freeze Hammer", "Сам бьёт молотком в тик, когда физика точно предсказывает улет врага во фриз.", "Auto-hammers an enemy the exact tick DDNet physics predicts a guaranteed freeze landing.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockAutoThrow, "Auto Hook Throw / Combo", "Отпускает хук (или бьёт молотом с хука) ровно в момент гарантированного броска во фриз.", "Automatically releases hook or executes hook+hammer combo when enemy trajectory lands in freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockAntiHook, "Anti-Hook Counter", "Мгновенно отбивает молотком или прыгает, когда враг захукал и тянет тебя во фриз.", "Instantly counter-hammers or jumps to escape when an enemy hooks you toward freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockEdgeGuard, "Edge Guard Assist", "Мягко тормозит у края фриза в размене, не мешая перепрыгивать.", "Brakes before stepping straight into freeze during edge fights while allowing jumps.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockNoAccidentalUnfreeze, "No Accidental Unfreeze", "Блокирует случайный клик молотком, который бы разморозил уже замороженного врага.", "Cancels accidental manual hammer swings that would unfreeze an enemy you just froze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockFreezeShield, "DDNet-AI Freeze Shield", "Щит движения Guard() из ddnet-ai: вмешивается в последнюю миллисекунду, только если без него нет выхода из фриза.", "ddnet-ai 2-tick escape shield for manual movement; only intervenes when no safe escape would remain.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockAirDodge, "Air-Strafe Freeze Dodge", "Когда тебя подбили молотом в сторону фриза — сам выкручивает стрейф и жмёт дабл-джамп на возврат.", "Auto air-strafes away from freeze and times air-jump when knocked toward freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockWallSave, "Auto Wall Rescue Hook", "Когда падаешь во фриз без прыжка — ищет по физике безопасный хук за стену/потолок и вытаскивает.", "Physics-verified ceiling/wall hook rescue when falling into freeze without air-jump.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockHammerDodge, "Lethal Hammer Dodge", "Авто-уворот/прыжок, когда враг вышел на смертельный угол молота, скидывающий тебя во фриз.", "Automatically micro-dodges or jumps when an enemy has a lethal hammer angle into freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockTubeCross, "Auto CLB Tube Swing", "На Copy Love Box сам перелетает фриз-трубу в ВБ (физика ddnet-ai), когда идёшь к краю трубы.", "Executes ddnet-ai physics tube crossing on Copy Love Box when walking toward the left or right tube.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBlockAssistVisuals, "Freeze-Throw Visuals", "Зелёная дуга гарантированного фриз-удара на враге + красное кольцо, если молот врага убьёт тебя.", "Draws green freeze-throw arcs on enemies and red threat rings when enemy hammer would freeze you.");
	}

	const float RightColumnEndY = RightColumn.y;

	CUIRect ScrollContentRect;
	ScrollContentRect.x = ScrollContentX;
	ScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + 20.0f;
	ScrollContentRect.w = ScrollContentW;
	ScrollContentRect.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollContentRect);

	BestClientSettingsSearch::ClearActiveScrollRegion(&s_ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsArgonVisuals(CUIRect MainView)
{
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 50.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);
	BestClientSettingsSearch::SetActiveScrollRegion(&s_ScrollRegion);

	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float ScrollContentX = MainView.x;
	const float ScrollContentW = MainView.w;

	const float MarginBetweenViews = 20.0f;
	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(3.0f, nullptr, &LeftView);
	RightView.VSplitRight(3.0f, &RightView, nullptr);

	CUIRect LeftColumn = LeftView;
	LeftColumn.HSplitTop(6.0f, nullptr, &LeftColumn);

	// Card 1: Player Prediction (10 rows -> 379px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 379.0f, "Player Prediction");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPlayerPred, "Player Prediction", "Показывает будущий путь тишки.", "Renders predicted future trajectory path.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonPlayerPredStyle, 0, 1, "Prediction Style", "Вид пути: линия (0) или точки (1).", "", "Style of path display: 0 = Line, 1 = Dots.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonPlayerPredTicks, 10, 150, "Prediction Ticks", "Насколько далеко видно путь.", " ticks", "Lookahead prediction ticks depth.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonPlayerPredAccuracy, 0, 2, "Prediction Accuracy", "Точность симуляции: быстрая (0), нормальная (1), суб-тик (2).", "", "Physics simulation accuracy level.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonPlayerPredOpacity, 10, 100, "Prediction Opacity", "Прозрачность пути.", "%", "Path line/dots opacity.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPlayerPredFreezeCol, "Freeze Highlight Color", "Отдельный цвет для фриза на пути.", "Colors path segment when passing through freeze tiles.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPlayerPredOthersFreezeCol, "Others Freeze Color", "Отдельный цвет для чужого фриза.", "Colors other players prediction path when passing freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPlayerPredOthers, "Other Tees Prediction", "Пути остальных игроков.", "Shows trajectory predictions for opponents and teammates.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPlayerPredRenderTee, "Render Ghost Tee", "Тишка-призрак в конце пути.", "Renders ghost tee marker at the predicted destination.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonPlayerPredHookTrail, "Hook Release Trail", "Путь при отпускании хука.", "Renders ballistic trail when releasing active hook.");
	}

	// Card 2: Module List & Tactical Overlays (7 rows -> 277px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 277.0f, "Module List & Tactical Overlays");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonModuleList, "Module List", "Список включённых функций на экране.", "Renders active cheat and automation modules list.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonModuleListCorner, 0, 3, "Module List Corner", "Угол экрана (0:TL, 1:TR, 2:BL, 3:BR).", "", "Screen corner: 0 = Top-Left, 1 = Top-Right, 2 = Bottom-Left, 3 = Bottom-Right.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonModuleListAnimSpeed, 1, 20, "Module List Anim Speed", "Скорость анимации списка.", "", "Animation speed multiplier.");
		DoArgonCardRowSlider(&Card, (int *)&g_Config.m_ClArgonModuleListColor, 0, 360, "Module List Hue", "Цвет текста списка.", "°", "Text accent hue color.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotTargetBoxes, "Square Target Boxes", "Чёткие квадратные боксы с полупрозрачной заливкой.", "Renders clean closed square boxes around targets.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoUnfreezeVisual, "Trajectory & Laser Visuals", "Отображение линий траектории и рикошета лазера.", "Draws predicted trajectory lines and laser bounce path on screen.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAimbotNotifications, "In-Chat Notifications", "Уведомления в игровом чате о срабатывании функций.", "Prints notification messages in chat.");
	}

	// Card 5: Tee Glow & Cosmetic Accessories (1 live preview showcase + 30 rows -> 1315px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 1315.0f, "Tee Glow & Cosmetic Accessories");
		DoArgonCosmeticsPreview(&Card);

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTeeGlow, "Tee Radial Glow Aura", "Мягкая круговая аура свечения вокруг персонажа.", "Renders radial emissive glow aura behind Tee.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonTeeGlowColor, "Glow Aura Color", "Выбор цвета ауры в палитре цветов.", ColorRGBA(0.2f, 0.85f, 1.0f, 1.0f), "Custom color for Tee glow aura.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTeeGlowRadius, 10, 80, "Glow Radius", "Радиус рассеивания ауры свечения.", " px", "Radius of emissive glow aura in pixels.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTeeGlowFriends, "Glow on Friends", "Отображать ауру свечения у друзей из списка.", "Also render glow aura around DDNet friends.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTeeGlowRainbow, "Rainbow Glow Cycle", "Плавная динамическая смена спектра радуги.", "Cycles glow aura hue continuously through rainbow spectrum.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessories, "Cosmetic Accessories", "Мастер-переключатель визуальных аксессуаров.", "Master toggle for Tee cosmetic accessories.");

		// Wings (Normal)
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesWings, "Animated Wings (Sides)", "Классические анимированные взмахивающие крылья по бокам.", "Renders classic animated flapping angel wings on the sides of Tee.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesWingsColor, "Wings Color", "Цвет обычных крыльев в палитре цветов.", ColorRGBA(0.95f, 0.95f, 1.0f, 1.0f), "Custom color for wings.");

		// Laser Wings (Back)
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesLaserWings, "Laser Energy Wings (Back)", "Лазерные крылья мехи за спиной тишки.", "Renders futuristic laser energy wings attached to the spine on Tee's back.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesLaserWingsColor, "Laser Wings Color", "Цвет лазерных крыльев в палитре цветов.", ColorRGBA(0.2f, 0.9f, 1.0f, 1.0f), "Custom color for laser wings.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAccessoriesLaserWingsBeams, 2, 6, "Laser Wing Beams", "Количество лазерных лучей на крыле.", "", "Number of energy laser beams per wing.");

		// Katana (Back)
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesKatana, "Cyber Katana (Back)", "Неоновая катана в ножнах по диагонали за спиной.", "Wears diagonal sheathed katana / cyber blade across the back with swaying tassel.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesKatanaColor, "Katana Accent Color", "Цвет акцентов и свечения катаны.", ColorRGBA(0.2f, 0.9f, 1.0f, 1.0f), "Custom color for katana neon accents.");

		// Demon Horns
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesHorns, "Demon / Cyber Horns", "Изогнутые светящиеся рога демона на голове.", "Renders curved glowing demonic / cyber horns with gradient and rune bands.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesHornsColor, "Horns Color", "Цвет рогов демона в палитре цветов.", ColorRGBA(1.0f, 0.25f, 0.35f, 1.0f), "Custom color for demon horns.");

		// Royal Crown
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesCrown, "Royal Golden Crown", "Золотая королевская корона с сияющими самоцветами.", "Wears royal golden king crown with glowing embedded gems.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesCrownColor, "Crown Gems Color", "Цвет драгоценных камней короны.", ColorRGBA(1.0f, 0.15f, 0.25f, 1.0f), "Custom color for crown gemstones.");

		// Orbiting Mystic Runes / Orbs
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesOrbiters, "Orbiting Mystic Orbs", "Вращающиеся магические сферы с шлейфом вокруг тишки.", "Renders glowing runic energy orbs orbiting smoothly around Tee in 3D projection.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesOrbitersColor, "Orbiting Orbs Color", "Цвет парящих сфер в палитре цветов.", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f), "Custom color for orbiting orbs.");

		// Devil Tail
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesTail, "Devil / Cyber Tail", "Анимированный виляющий хвост демона со стрелой.", "Renders animated sinuous devil/cyber tail with spade tip behind Tee.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesTailColor, "Tail Color", "Цвет хвоста в палитре цветов.", ColorRGBA(1.0f, 0.2f, 0.3f, 1.0f), "Custom color for devil tail.");

		// Cyber Halo Ring
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesHalo, "Cyber Halo Ring", "Парящий неоновый нимб над головой персонажа.", "Renders floating glowing neon halo above Tee.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesHaloColor, "Halo Color", "Цвет нимба в палитре цветов.", ColorRGBA(1.0f, 0.9f, 0.3f, 1.0f), "Custom color for floating halo.");

		// China Hat
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesChinaHat, "China Hat (Conical)", "Азиатская коническая шляпа на голове тишки.", "Renders asian conical straw hat on top of Tee head.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesHatColor, "China Hat Color", "Цвет шляпы в палитре цветов.", ColorRGBA(0.95f, 0.78f, 0.45f, 1.0f), "Custom color for conical china hat.");

		// Friends
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesFriends, "Accessories on Friends", "Отображать аксессуары также у друзей.", "Also render accessories on DDNet friends.");

		// Stylized Tee Chest / Breasts Cosmetic
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesBreasts, "Tee Breasts (Cosmetic)", "Стилизованная грудь на теле тишки с топом и физикой.", "Adds stylized anime-style chest / cleavage to Tee with bra top.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAccessoriesBreastsSize, 1, 4, "Bust Size", "Размер груди (1: Small, 2: Medium, 3: Large, 4: Oppai).", "", "Adjust chest bust size from 1 to 4.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAccessoriesBreastsColor, "Bra / Top Color", "Цвет топа / бюстгальтера в палитре цветов.", ColorRGBA(1.0f, 0.45f, 0.65f, 1.0f), "Custom color for bikini / bra top.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAccessoriesBreastsPhysics, "Jiggle / Bounce Physics", "Динамическая физика покачивания груди при движении.", "Dynamic jiggle and bounce physics when running and jumping.");
	}

	const float LeftColumnEndY = LeftColumn.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(6.0f, nullptr, &RightColumn);

	// Card 3: Weapon Trajectory (9 rows -> 345px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 345.0f, "Weapon Trajectory & Projectiles");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTraj, "Weapon Trajectory", "Показывает, куда уйдёт выстрел.", "Renders weapon aim trajectory.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonWeaponTrajTicks, 10, 150, "Trajectory Ticks", "Длина траектории.", " ticks", "Length of trajectory in simulation ticks.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonWeaponTrajOpacity, 10, 100, "Trajectory Opacity", "Прозрачность траектории.", "%", "Opacity of predicted line.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTrajMarker, "Projectile Marker", "Метка снаряда в конце линии.", "Renders marker at predicted impact point.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTrajBounces, "Bounce Markers", "Метки точек отскока.", "Renders markers on grenade ricochet points.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTrajGun, "Gun Trajectory", "Траектория пистолета.", "Show pistol trajectory.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTrajShotgun, "Shotgun Trajectory", "Траектория шотгана.", "Show shotgun spread trajectories.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTrajGrenade, "Grenade Trajectory", "Траектория гранаты.", "Show ballistic grenade launcher arc.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonWeaponTrajLaser, "Laser Line", "Линия лазера.", "Show laser ray and ricochet bounce.");
	}

	// Card 4: Bullet Lines & HUD Tracers (12 rows -> 447px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 447.0f, "Bullet Lines & HUD Tracers");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBulletLine, "Bullet Line", "Линии для снарядов в воздухе.", "Renders tracer lines for active airborne projectiles.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBulletLineFade, 100, 3000, "Line Fade Time", "Время угасания линий снарядов.", " ms", "Fade time in milliseconds for projectile trails.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBulletLineMax, 10, 200, "Max Bullet Lines", "Максимальное число линий одновременно.", "", "Maximum active projectile tracer lines.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBulletLineColorMode, 0, 2, "Line Color Mode", "Режим цвета: оружие (0), радуга (1), статика (2).", "", "Color style for projectile lines.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonBulletLineOpacity, 10, 100, "Bullet Line Opacity", "Прозрачность линий.", "%", "Opacity of projectile bullet lines.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBulletLineLocal, "Local Projectiles", "Линии своих снарядов.", "Renders lines for self-fired projectiles.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBulletLineEnemy, "Enemy Projectiles", "Линии снарядов противников.", "Renders lines for enemy projectiles.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBulletLineTeam, "Teammate Projectiles", "Линии снарядов союзников.", "Renders lines for teammate projectiles.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonBulletLineEndMarker, "End Marker", "Метка в конце полёта.", "Draws marker at current projectile head.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHudTracers, "HUD Snap Tracers", "Линии-трейсеры от прицела к видимым целям.", "Draws snap lines from center of screen to visible enemies.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonHudTracersThickness, 1, 10, "Tracer Thickness", "Толщина линий трейсеров.", " px", "Line thickness for HUD snap tracers.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHudTracersShowHits, "Show Hit Markers", "Маркер попадания на конце трейсера.", "Renders hit impact markers.");
	}

	// Card 6: Rainbow Tee & Chroma Visuals (7 rows -> 277px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 277.0f, "Rainbow Tee & Chroma Visuals");
		DoArgonCardRowToggle(&Card, &g_Config.m_TcRainbowTees, "Rainbow Tee", "Плавная радужная смена цветов скина персонажа.", "Toggles chromatic cycling colors on Tee skin.");
		DoArgonCardRowRadio3(&Card, &g_Config.m_TcRainbowTeePart, "Rainbow Target", "Часть скина для радужной смены.", "Все", "Тело", "Ноги", "0 = All (Body & Feet), 1 = Body only, 2 = Feet only.");
		DoArgonCardRowSlider(&Card, &g_Config.m_TcRainbowSpeed, 10, 400, "Rainbow Speed", "Скорость анимации спектра радуги.", "%", "Chroma cycle speed multiplier.");
		DoArgonCardRowSlider(&Card, &g_Config.m_TcRainbowMode, 1, 4, "Chroma Mode", "Режим: 1: Радуга, 2: Пульс, 3: Тьма, 4: Случайный.", "", "Chroma pattern: 1 = Rainbow, 2 = Pulse, 3 = Darkness, 4 = Random.");
		DoArgonCardRowToggle(&Card, &g_Config.m_TcRainbowOthers, "Rainbow on Others", "Отображать радугу на остальных игроках.", "Applies rainbow cycling skin to other visible players.");
		DoArgonCardRowToggle(&Card, &g_Config.m_TcRainbowWeapon, "Rainbow Weapon", "Радужный перелив цвета экипированного оружия.", "Applies chroma color cycle to active held weapon.");
		DoArgonCardRowToggle(&Card, &g_Config.m_TcRainbowHook, "Rainbow Hook", "Радужная расцветка летящего крюка.", "Applies rainbow colors to hook head and chain.");
	}

	// Card 7: Minecraft & CS Cheat Visuals (9 rows -> 345px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 345.0f, "Minecraft & CS Cheat Visuals");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTargetCircle, "Target Circle (KillAura)", "Вращающийся голографический круг захвата цели в стиле Minecraft Rise/LiquidBounce.", "Renders rotating holographic neon target circle ESP around locked/nearest aimbot target.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonTargetCircleColor, "Target Circle Color", "Цвет голографического круга цели.", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f), "Custom color for target aura circle.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTargetCircleRainbow, "Rainbow Target Circle", "Радужный режим круга захвата цели.", "Cycles target circle color in chroma rainbow.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonOffscreenArrows, "Offscreen Indicator Arrows", "Стрелки-указатели на врагов за границами экрана в стиле CS:GO Skeet/Neverlose.", "Renders sleek directional offscreen arrows with distance tags.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonOffscreenArrowsColor, "Offscreen Arrows Color", "Цвет стрелок-указателей.", ColorRGBA(1.0f, 0.35f, 0.35f, 1.0f), "Custom color for offscreen enemy arrows.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonOffscreenArrowsRadius, 100, 450, "Arrows Screen Radius", "Радиус отображения стрелок от центра экрана.", " px", "Screen radius distance for offscreen indicators.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonMovementTrail, "Movement Ribbon Trail", "Светящаяся неоновая лента перемещения персонажа (Breadcrumbs) из Minecraft читов.", "Renders smooth glowing fading ribbon trail behind Tee motion path.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonMovementTrailColor, "Movement Trail Color", "Цвет неонового шлейфа перемещения.", ColorRGBA(0.2f, 0.9f, 1.0f, 1.0f), "Custom color for movement ribbon trail.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonMovementTrailRainbow, "Rainbow Movement Trail", "Радужный перелив ленты движения.", "Cycles movement trail in chroma rainbow colors.");
	}

	// Card 8: Extended Cyber Visuals & HUD (14 rows -> 499px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 499.0f, "Extended Cyber Visuals & HUD");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonSoundEsp, "Sound ESP Sonar Waves", "Расходящиеся кольца сонара и метки звуков прыжков, выстрелов и шагов.", "Renders expanding sonar ripples and audio ESP tags through walls and offscreen.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonSoundEspColor, "Sound ESP Color", "Цвет колец звукового сонара.", ColorRGBA(0.2f, 0.95f, 0.7f, 1.0f), "Custom color for sound sonar pulses.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonSoundEspRadius, 50, 600, "Sonar Wave Radius", "Максимальный радиус расширения волны звука.", " px", "Max radius for sound ESP sonar wave.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonSoundEspRainbow, "Rainbow Sound Sonar", "Радужный перелив колец сонара звуков.", "Cycles sound ESP sonar waves in chroma rainbow.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonSpeedometer, "Cyber Speedometer HUD", "Футуристический цифровой спидометр с шкалой ускорения.", "Renders high-tech digital speedometer and dynamic acceleration meter.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonSpeedometerScale, 50, 200, "Speedometer Scale", "Масштаб виджета спидометра.", "%", "Size scale multiplier for speedometer HUD.");
		DoArgonCardRowRadio3(&Card, &g_Config.m_ClArgonSpeedometerPos, "Speedometer Position", "Расположение на экране.", "Снизу", "Сверху", "Прицел", "0 = Bottom center, 1 = Top right, 2 = Under crosshair.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonSpeedometerColor, "Speedometer Color", "Цвет акцентов и цифр спидометра.", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f), "Custom color for cyber speedometer.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAirJumpRings, "Air-Jump Shockwave Rings", "Голографические ударные кольца и всплеск энергии при дабл-джампе.", "Emits expanding planar shockwave rings under feet when performing air jump.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonAirJumpRingsColor, "Air-Jump Rings Color", "Цвет ударных волн прыжка в воздухе.", ColorRGBA(0.35f, 0.85f, 1.0f, 1.0f), "Custom color for air jump shockwaves.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAirJumpRingsRainbow, "Rainbow Air-Jump Rings", "Радужный режим ударных волн прыжка.", "Rainbow cycling air-jump shockwave rings.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonLaserShockwave, "Laser Impact Shockwaves", "Неоновые ударные кольца и искры при отскоке и попадании лазера.", "Emits expanding impact wave and sparks when laser bounces or strikes.");
		DoArgonCardRowColorPicker(&Card, &g_Config.m_ClArgonLaserShockwaveColor, "Laser Shockwave Color", "Цвет волны удара лазера.", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f), "Custom color for laser impact shockwave.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonFreezeVignette, "Freeze Frosted Vignette", "Морозная ледяная виньетка по краям экрана с пульсацией опасности.", "Renders frosted ice vignette around screen borders with proximity warning.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonFreezeVignetteIntensity, 20, 100, "Vignette Intensity", "Интенсивность ледяной виньетки.", "%", "Visual intensity of frosted freeze vignette.");
	}

	const float RightColumnEndY = RightColumn.y;

	CUIRect ScrollContentRect;
	ScrollContentRect.x = ScrollContentX;
	ScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + 20.0f;
	ScrollContentRect.w = ScrollContentW;
	ScrollContentRect.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollContentRect);

	BestClientSettingsSearch::ClearActiveScrollRegion(&s_ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsArgonAutomation(CUIRect MainView)
{
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 50.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);
	BestClientSettingsSearch::SetActiveScrollRegion(&s_ScrollRegion);

	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float ScrollContentX = MainView.x;
	const float ScrollContentW = MainView.w;

	const float MarginBetweenViews = 20.0f;
	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(3.0f, nullptr, &LeftView);
	RightView.VSplitRight(3.0f, &RightView, nullptr);

	CUIRect LeftColumn = LeftView;
	LeftColumn.HSplitTop(6.0f, nullptr, &LeftColumn);

	// Card 1: Dummy Fly System (7 rows -> 277px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 277.0f, "Dummy Fly & Autopilot Systems");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyFly, "Dummy Fly", "Дамми сами поднимают тишку хуком и хаммером.", "Automated tandem flying using hook and hammer boosts.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyFlyAutopilot, "Autopilot + Free Camera", "Полёт всей группы к точке под курсором.", "Flies group towards mouse cursor target.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonDummyFlyMode, 0, 2, "Dummy Fly Mode", "Выбор действий: хук (0), хаммер (1) или оба (2).", "", "Fly action: 0 = Hook, 1 = Hammer, 2 = Both.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyFlyHitFrozen, "Hit if Frozen", "Удары хаммером по замороженной тишке.", "Allow hammer hits on frozen tee.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDummyFlyTripple, "Tripple Fly", "Цепочка из трёх тишек для трипл-флая.", "Synchronized triple-tee chain flying.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonDummyFlyTrippleMode, 0, 1, "Tripple Mode", "Когда держать хук на третьей тишке.", "", "Tripple hook timing mode.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonDummyFlyTrippleDist, 50, 500, "Tripple Distance", "Дистанция срабатывания хука в цепочке.", " px", "Chain hook trigger distance.");
	}

	// Card 2: Autopilots: Jet Ride & Hook Ride (9 rows -> 345px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 345.0f, "Special Movement & Autopilots");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonJetRide, "Jet Ride", "Автопилот полёта на джетпаке.", "Autopilot navigation using jetpack recoil.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonJetRideSpeed, 1, 50, "Jet Ride Speed", "Скорость управления точкой пути.", "", "Jet ride waypoint speed multiplier.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonJetRideRenderLine, "Jet Ride: Render Line", "Показывает линию пути.", "Render destination guide line.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonJetRideRenderTee, "Jet Ride: Render Tee", "Показывает тишку в конце пути.", "Render preview ghost tee.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHookRide, "Hook Ride", "Автопилот полёта на хуке.", "Autopilot flight using hook latching.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonHookRideSpeed, 1, 50, "Hook Ride Speed", "Скорость управления точкой пути.", "", "Hook ride waypoint speed multiplier.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHookRideRenderLine, "Hook Ride: Render Line", "Показывает линию пути.", "Render hook ride line.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonHookRideRenderTee, "Hook Ride: Render Tee", "Показывает тишку в конце пути.", "Render hook preview tee.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonMoonWalk, "Moon Walk", "Ноги бегут в одну сторону, а тишка едет в другую.", "Animated reversed moonwalk movement.");
	}

	// Card 3: Multi-Dummy Profiles (1-4 Dummies)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 240.0f, "Multi-Dummy Profiles (1-4 Dummies)");

		// Slot Selector: [1] [2] [3] [4]
		CUIRect Row, Label, Buttons;
		Card.HSplitTop(26.0f, &Row, &Card);
		Row.VSplitLeft(100.0f, &Label, &Buttons);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		Ui()->DoLabel(&Label, "Active Preset:", 12.0f, TEXTALIGN_ML);

		float BtnW = Buttons.w / 4.0f;
		static CButtonContainer s_aSlotBtns[4];
		for(int i = 0; i < 4; ++i)
		{
			CUIRect BtnRect;
			Buttons.VSplitLeft(BtnW, &BtnRect, &Buttons);
			char aLabel[16];
			str_format(aLabel, sizeof(aLabel), "Dummy %d", i + 1);
			int Checked = (g_Config.m_ClArgonDummySlot == i + 1);
			if(DoButton_Menu(&s_aSlotBtns[i], aLabel, Checked, &BtnRect, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, Checked ? ColorRGBA(0.2f, 0.8f, 1.0f, 0.7f) : ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
			{
				GameClient()->m_Argon.SwitchDummyPreset(i + 1);
			}
		}

		Card.HSplitTop(6.0f, nullptr, &Card);

		int Slot = std::clamp(g_Config.m_ClArgonDummySlot, 1, 4);
		char *pName = (Slot == 1) ? g_Config.m_ClArgonDummyName1 :
		              (Slot == 2) ? g_Config.m_ClArgonDummyName2 :
		              (Slot == 3) ? g_Config.m_ClArgonDummyName3 :
		                            g_Config.m_ClArgonDummyName4;
		char *pClan = (Slot == 1) ? g_Config.m_ClArgonDummyClan1 :
		              (Slot == 2) ? g_Config.m_ClArgonDummyClan2 :
		              (Slot == 3) ? g_Config.m_ClArgonDummyClan3 :
		                            g_Config.m_ClArgonDummyClan4;
		char *pSkin = (Slot == 1) ? g_Config.m_ClArgonDummySkin1 :
		              (Slot == 2) ? g_Config.m_ClArgonDummySkin2 :
		              (Slot == 3) ? g_Config.m_ClArgonDummySkin3 :
		                            g_Config.m_ClArgonDummySkin4;

		DoArgonCardRowEdit(&Card, pName, 16, "Preset Name", "Имя тишки для этого слота дамми.", "Nickname for this dummy slot.");
		DoArgonCardRowEdit(&Card, pClan, 12, "Preset Clan", "Клан тишки для этого слота дамми.", "Clan tag for this dummy slot.");
		DoArgonCardRowEdit(&Card, pSkin, 24, "Preset Skin", "Скин тишки для этого слота дамми.", "Skin for this dummy slot.");

		Card.HSplitTop(6.0f, nullptr, &Card);

		// Action buttons: [Apply Slot] [Launch App] [Toggle Control]
		CUIRect ActionsRow, Btn1, Btn2, Btn3;
		Card.HSplitTop(26.0f, &ActionsRow, &Card);
		ActionsRow.VSplitLeft(ActionsRow.w / 3.0f, &Btn1, &ActionsRow);
		ActionsRow.VSplitMid(&Btn2, &Btn3, 4.0f);

		static CButtonContainer s_ApplyBtn, s_LaunchBtn, s_ToggleCtrlBtn;
		if(DoButton_Menu(&s_ApplyBtn, "Apply Slot", 0, &Btn1, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, ColorRGBA(0.2f, 0.6f, 0.9f, 0.5f)))
		{
			GameClient()->m_Argon.SwitchDummyPreset(Slot);
		}
		if(DoButton_Menu(&s_LaunchBtn, "Launch App", 0, &Btn2, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, ColorRGBA(0.2f, 0.8f, 0.4f, 0.5f)))
		{
			GameClient()->m_Argon.LaunchDummyInstance(Slot);
		}
		if(DoButton_Menu(&s_ToggleCtrlBtn, g_Config.m_ClDummy ? "Control: Dummy" : "Control: Main", g_Config.m_ClDummy, &Btn3, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, g_Config.m_ClDummy ? ColorRGBA(1.0f, 0.6f, 0.2f, 0.6f) : ColorRGBA(0.3f, 0.3f, 0.3f, 0.5f)))
		{
			Console()->ExecuteLine("argon_dummy_control", IConsole::CLIENT_ID_UNSPECIFIED);
		}
	}

	const float LeftColumnEndY = LeftColumn.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(6.0f, nullptr, &RightColumn);

	// Card 3: Chat Automation (18 rows -> 651px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 651.0f, "Chat Automation & Emotes");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoReply, "Auto Reply", "Автоматически отвечает в чате.", "Auto replies to chat messages.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoReplyCooldown, 1, 60, "Reply Cooldown", "Задержка между авто-ответами.", " s", "Cooldown in seconds between automated replies.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoReplyMentions, "Reply to Mentions", "Отвечать на упоминания твоего ника.", "Reply when tagged in chat.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonAutoReplyMentionText, sizeof(g_Config.m_ClArgonAutoReplyMentionText), "Mention Reply Text", "Текст ответа на упоминание.", "Auto reply text for mentions.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoReplyWhispers, "Reply to Whispers", "Отвечать на личные сообщения.", "Reply to incoming private messages.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonAutoReplyWhisperText, sizeof(g_Config.m_ClArgonAutoReplyWhisperText), "Whisper Reply Text", "Текст ответа на личное сообщение.", "Auto reply text for whispers.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoReplyMuted, "Auto Reply to Muted Players", "Автоматический ответ игрокам, которые у вас в муте.", "Automatically reply to players who are muted or in foes list.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonAutoReplyMutedText, sizeof(g_Config.m_ClArgonAutoReplyMutedText), "Muted Reply Text", "Текст ответа замученным игрокам.", "Auto reply text sent to muted players.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonJoinMessage, "Join Message", "Отправляет сообщение в чат после входа на сервер.", "Sends greeting message upon server connection.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonJoinMessageText, sizeof(g_Config.m_ClArgonJoinMessageText), "Join Message Text", "Текст этого сообщения.", "Text sent after connecting.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonKillSay, "Kill Say", "Пишет фразу в чат после твоего убийства.", "Sends chat phrase on scoring a kill.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonKillSayText, sizeof(g_Config.m_ClArgonKillSayText), "On Kill Phrase", "Фраза на убийство.", "Kill say chat message.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonDeathSay, "Death Say", "Пишет фразу в чат после твоей смерти.", "Sends chat phrase when you die.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonDeathSayText, sizeof(g_Config.m_ClArgonDeathSayText), "On Death Phrase", "Фраза на смерть.", "Death say chat message.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonEmoteSpam, "Emote Spam", "Спамит эмоции над тишкой.", "Periodically displays emoticons.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonEmoteSpamRandom, "Random Emote", "Каждый раз берёт случайную эмоцию.", "Picks random emoticon each trigger.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonEmoteSpamInterval, 50, 3000, "Emote Interval", "Пауза между эмоциями.", " ms", "Interval between emotions.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonEmoteSpamEmoticon, 0, 15, "Emoticon ID", "Какую эмоцию спамить.", "", "Emoticon index (0 to 15).");
	}

	// Card 4: Server & Voting Automation (11 rows -> 413px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 413.0f, "Anti-AFK & Voting Automation");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAntiAfk, "Anti AFK", "Имитирует активность, чтобы не кикнуло за простой.", "Simulates activity to prevent idle kick.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAntiAfkInterval, 500, 60000, "Anti AFK Interval", "Пауза между имитациями активности.", " ms", "Anti AFK pulse interval in milliseconds.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoTeam, "Auto Team", "Заходит в выбранную команду после входа.", "Automatically joins configured team upon connection.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoTeamNum, 0, 64, "Target Team Number", "Номер команды.", "", "Team number to join automatically.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoVote, "Auto Vote (F3/F4)", "Голосует автоматически в любом голосовании.", "Automatically casts vote when poll begins.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoVoteDelay, 0, 10000, "Vote Delay", "Задержка перед голосованием.", " ms", "Delay in ms before casting vote.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoVoteNo, "Vote No (F4)", "Голосовать против вместо «за».", "Vote No instead of Yes.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoKick, "Auto Kick Polls", "Сам запускает голосование за кик.", "Periodically initiates callvote kick.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonAutoKickSpecific, "Specific Target ID", "Кикать конкретного игрока вместо случайного.", "Kick specific player ID instead of random.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonAutoKickTargetId, 0, 64, "Kick Target ID", "Номер этого игрока.", "", "Player Client ID for kick vote.");
		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonAutoKickReason, sizeof(g_Config.m_ClArgonAutoKickReason), "Kick Reason", "Причина кика.", "Callvote kick reason text.");
	}

	const float RightColumnEndY = RightColumn.y;

	CUIRect ScrollContentRect;
	ScrollContentRect.x = ScrollContentX;
	ScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + 20.0f;
	ScrollContentRect.w = ScrollContentW;
	ScrollContentRect.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollContentRect);

	BestClientSettingsSearch::ClearActiveScrollRegion(&s_ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsArgonInfo(CUIRect MainView)
{
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 50.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);
	BestClientSettingsSearch::SetActiveScrollRegion(&s_ScrollRegion);

	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float ScrollContentX = MainView.x;
	const float ScrollContentW = MainView.w;

	const float MarginBetweenViews = 20.0f;
	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(3.0f, nullptr, &LeftView);
	RightView.VSplitRight(3.0f, &RightView, nullptr);

	CUIRect LeftColumn = LeftView;
	LeftColumn.HSplitTop(6.0f, nullptr, &LeftColumn);

	// Card 1: Developers Card (5arah only)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 95.0f, "ArgonClient Author & Developer", ColorRGBA(0.3f, 0.85f, 1.0f, 1.0f));

		// 5arah developer row
		{
			CUIRect DevRow, TeeRect, NameRect, LinkBtnRect;
			Card.HSplitTop(68.0f, &DevRow, &Card);
			DevRow.Draw(ColorRGBA(0.08f, 0.10f, 0.14f, 0.6f), IGraphics::CORNER_ALL, 6.0f);
			DevRow.Margin(6.0f, &DevRow);

			DevRow.VSplitLeft(56.0f, &TeeRect, &NameRect);
			NameRect.VSplitRight(32.0f, &NameRect, &LinkBtnRect);

			// Random skin selection for 5arah
			static int s_5arahSkinIdx = -1;
			const auto &vSkins = GameClient()->m_Skins.SkinList().Skins();
			if(s_5arahSkinIdx < 0 && !vSkins.empty())
				s_5arahSkinIdx = rand() % (int)vSkins.size();

			const char *p5arahSkin = (s_5arahSkinIdx >= 0 && s_5arahSkinIdx < (int)vSkins.size() && vSkins[s_5arahSkinIdx].SkinContainer()) ?
				vSkins[s_5arahSkinIdx].SkinContainer()->Name() : "greensward";

			RenderDevSkin(TeeRect.Center(), 48.0f, p5arahSkin, "greensward", true, 0, 0, 0, true, true,
				ColorRGBA(0.2f, 0.9f, 1.0f, 1.0f), ColorRGBA(0.1f, 0.5f, 1.0f, 1.0f));

			CUIRect LabelTitle, LabelSub;
			NameRect.HSplitTop(24.0f, &LabelTitle, &LabelSub);
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
			Ui()->DoLabel(&LabelTitle, "5arah", 16.0f, TEXTALIGN_ML);
			TextRender()->TextColor(0.3f, 0.85f, 1.0f, 1.0f);
			Ui()->DoLabel(&LabelSub, "ArgonClient Author & Developer", 10.5f, TEXTALIGN_ML);
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

			static CButtonContainer s_Btn5arahLink;
			if(Ui()->DoButton_FontIcon(&s_Btn5arahLink, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &LinkBtnRect, IGraphics::CORNER_ALL))
			{
				Client()->ViewLink("https://github.com");
			}
		}
	}

	const float LeftColumnEndY = LeftColumn.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(6.0f, nullptr, &RightColumn);

	// Card 2: Discord Rich Presence (2 rows -> 107px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 107.0f, "Discord Rich Presence (RPC)", ColorRGBA(0.45f, 0.7f, 1.0f, 1.0f));
		DoArgonCardRowEdit(&Card, g_Config.m_BcDiscordAppId, sizeof(g_Config.m_BcDiscordAppId), "Discord Application ID", "ID приложения Discord для отображения статуса.", "Discord Developer Portal Application Client ID.");
		DoArgonCardRowEdit(&Card, g_Config.m_BcDiscordImage, sizeof(g_Config.m_BcDiscordImage), "Discord Asset Image Key", "Ключ картинки логотипа в Discord RPC.", "Asset key name of the large image in Discord Rich Presence.");
	}

	// Card 3: Unified War & Teams Shortcuts (4 rows -> 175px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 175.0f, "Unified War & Teams System");
		static CButtonContainer s_BtnShowWarList;
		DoArgonCardRowButton(&Card, &s_BtnShowWarList, "Show War List", "War Enemies List", "Показать всех игроков в списке врагов (!warlist).", "war_list", "Prints active war enemy list into chat.");

		static CButtonContainer s_BtnClearWarList;
		DoArgonCardRowButton(&Card, &s_BtnClearWarList, "Clear War List", "Clear All Enemies", "Очистить список врагов (!unwar all).", "unwar all", "Removes all players from war list.");

		static CButtonContainer s_BtnShowTeamList;
		DoArgonCardRowButton(&Card, &s_BtnShowTeamList, "Show Team List", "Teammates List", "Показать список союзников (!teamlist).", "teamlist", "Prints active teammates list into chat.");

		static CButtonContainer s_BtnClearTeamList;
		DoArgonCardRowButton(&Card, &s_BtnClearTeamList, "Clear Team List", "Clear All Teammates", "Очистить список союзников (!unteam all).", "unteam all", "Removes all players from teammates list.");
	}

	const float RightColumnEndY = RightColumn.y;

	CUIRect ScrollContentRect;
	ScrollContentRect.x = ScrollContentX;
	ScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + 20.0f;
	ScrollContentRect.w = ScrollContentW;
	ScrollContentRect.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollContentRect);

	BestClientSettingsSearch::ClearActiveScrollRegion(&s_ScrollRegion);
	s_ScrollRegion.End();
}

void CMenus::RenderSettingsArgonTAS(CUIRect MainView)
{
	static CScrollRegion s_ScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 50.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_ScrollRegion.Begin(&MainView, &ScrollParams);
	BestClientSettingsSearch::SetActiveScrollRegion(&s_ScrollRegion);

	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);
	const float ScrollContentX = MainView.x;
	const float ScrollContentW = MainView.w;

	const float MarginBetweenViews = 20.0f;
	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(3.0f, nullptr, &LeftView);
	RightView.VSplitRight(3.0f, &RightView, nullptr);

	CUIRect LeftColumn = LeftView;
	LeftColumn.HSplitTop(6.0f, nullptr, &LeftColumn);

	CArgonTas &Tas = GameClient()->m_Argon.m_Tas;

	// Card 1: Recording & Playback (7 rows -> 305px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 305.0f, "Recording & Playback");

		static CButtonContainer s_BtnRecord;
		const char *pRecLabel = Tas.IsRecording() ? "Stop Recording" : "Start Recording";
		DoArgonCardRowButton(&Card, &s_BtnRecord, pRecLabel, "Record / Stop", "Начинает и останавливает запись.", "argon_tas_record", "Start or stop TAS recording.");

		static CButtonContainer s_BtnPause;
		const char *pPauseLabel = Tas.IsPaused() ? "Unpause" : "Pause";
		DoArgonCardRowButton(&Card, &s_BtnPause, pPauseLabel, "Pause / Unpause", "Ставит запись на паузу.", "argon_tas_pause", "Pause or unpause recording.");

		static CButtonContainer s_BtnPlay;
		const char *pPlayLabel = Tas.IsPlaying() ? "Stop Playback" : "Start Playback";
		DoArgonCardRowButton(&Card, &s_BtnPlay, pPlayLabel, "Play / Stop", "Воспроизводит запись на сервере.", "argon_tas_play", "Start or stop TAS playback on server.");

		static CButtonContainer s_BtnClear;
		DoArgonCardRowButton(&Card, &s_BtnClear, "Clear Memory", "Clear", "Удаляет текущую запись из памяти.", "argon_tas_clear", "Clears recorded frames from memory.");

		static CButtonContainer s_BtnReset;
		DoArgonCardRowButton(&Card, &s_BtnReset, "Kill & Reset", "Reset", "Убивает тишку, чтобы начать участок заново.", "argon_tas_reset", "Kill character and restart section.");

		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasTps, 1, 200, "TPS", "Скорость хода времени при записи.", " tps", "Ticks per second / simulation speed.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoShowall, "Auto Showall (send /showall)", "Отправляет /showall при старте записи.", "Sends /showall to server on record start.");
	}

	// Card 2: Part System (4 rows -> 175px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 175.0f, "Part System");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasPartSystem, "Enabled", "Запись по частям — по одной тишке за проход.", "Record run in parts (one player per pass).");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasPartMode, "Pairs / Each tee", "Писать парами тишек (вкл) или каждую отдельно (выкл).", "Record in pairs or each tee individually.");
		DoArgonCardRowRadio3(&Card, &g_Config.m_ClArgonTasPairGroup, "Pairs Grouping", "Как тишки разбиваются на пары.", "1+2 | 3+4", "1+3 | 2+4", "1+4 | 2+3", "Pair breakdown layout.");

		static CButtonContainer s_BtnSwapPart;
		char aSwapLabel[64];
		str_format(aSwapLabel, sizeof(aSwapLabel), "Next Part (%d/4)", Tas.CurrentPart() + 1);
		DoArgonCardRowButton(&Card, &s_BtnSwapPart, aSwapLabel, "Swap pair / Next tee", "Переключает запись на следующую часть.", "argon_tas_swap_part", "Switches active part/tee for recording.");
	}

	// Card 3: Manual Step & Timing (3 rows -> 135px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 135.0f, "Manual Step & Timing");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasRewindTicks, 1, 200, "Rewind ticks", "Размер шага отката назад.", " ticks", "Step size for manual rewinding.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasForwardTicks, 1, 200, "Forward ticks", "Размер шага прокрутки вперёд.", " ticks", "Step size for fast forwarding.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasResetDelay, 0, 1000, "Reset delay", "Задержка между убийствами, как на сервере.", " ms", "Delay between kill commands in ms.");
	}

	// Card 4: Auto Rewind, Forward & Pause (11 rows -> 410px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 410.0f, "Auto Rewind, Forward & Pause");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoRewind, "Auto Rewind Enabled", "Автоматически откатывает запись при ошибке.", "Auto rewind on mistake.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasAutoRewindTicks, 5, 200, "Rewind Ticks", "На сколько откатывать при срабатывании.", " ticks", "Ticks to rollback on trigger.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoRewindFreeze, "Rewind on Freeze", "Откат при попадании во фриз.", "Rewind on hitting freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoRewindDeath, "Rewind on Death", "Откат при смерти.", "Rewind on death.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoRewindTele, "Rewind on Tele", "Откат при телепорте.", "Rewind on teleport.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoForward, "Auto Forward Enabled", "Автоматически проматывает фриз вперёд.", "Fast-forward through freeze.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasAutoForwardTicks, 5, 200, "Look Ahead Ticks", "На сколько тиков смотреть вперёд.", " ticks", "Look ahead ticks for auto forward.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoPause, "Auto Pause Enabled", "Автоматически ставит запись на паузу.", "Pause recording on event.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoPauseFreeze, "Pause on Freeze", "Пауза при попадании во фриз.", "Pause on freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoPauseDeath, "Pause on Death", "Пауза при смерти.", "Pause on death.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasAutoPauseTele, "Pause on Tele", "Пауза при телепорте.", "Pause on teleport.");
	}

	// Card 5: Path & HUD Visuals (5 rows -> 210px)
	{
		CUIRect Card = BeginArgonCard(&LeftColumn, 210.0f, "Path & HUD Visuals");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasDrawPath, "Draw Path", "Рисует линию пути записи.", "Renders trajectory path line.");
		DoArgonCardRowColorPicker(&Card, (unsigned int *)&g_Config.m_ClArgonTasPathColor, "Path Color", "Цвет линии пути.", ColorRGBA(0.0f, 1.0f, 0.5f, 1.0f), "Color of path trajectory.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasPathFrames, 0, 1000, "Show Frames", "Сколько кадров пути показывать (0 = all).", " frames", "Number of path frames rendered around current tick.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasStartTees, "Start Tees", "Показывает стартовые позиции тишек.", "Render markers at starting positions of all recorded tees.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasRecordInfo, "Record Info HUD", "Панель с данными записи на экране.", "Render on-screen TAS status and input overlay.");
	}

	const float LeftColumnEndY = LeftColumn.y;

	CUIRect RightColumn = RightView;
	RightColumn.HSplitTop(6.0f, nullptr, &RightColumn);

	// Card 6: Hotkeys (8 rows -> 305px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 305.0f, "Hotkeys");
		static CButtonContainer s_BtnRRecord, s_BtnCRecord;
		DoArgonCardRowKey(&Card, "argon_tas_record", "Record Key", "Клавиша включения записи.", &s_BtnRRecord, &s_BtnCRecord, "Toggle recording.");

		static CButtonContainer s_BtnRPlay, s_BtnCPlay;
		DoArgonCardRowKey(&Card, "argon_tas_play", "Play Key", "Клавиша воспроизведения.", &s_BtnRPlay, &s_BtnCPlay, "Toggle playback.");

		static CButtonContainer s_BtnRPause, s_BtnCPause;
		DoArgonCardRowKey(&Card, "argon_tas_pause", "Pause Key", "Клавиша паузы.", &s_BtnRPause, &s_BtnCPause, "Toggle pause.");

		static CButtonContainer s_BtnRClear, s_BtnCClear;
		DoArgonCardRowKey(&Card, "argon_tas_clear", "Clear Key", "Клавиша удаления записи.", &s_BtnRClear, &s_BtnCClear, "Clear recording.");

		static CButtonContainer s_BtnRReset, s_BtnCReset;
		DoArgonCardRowKey(&Card, "argon_tas_reset", "Reset Key", "Клавиша убийства тишки.", &s_BtnRReset, &s_BtnCReset, "Kill tee and restart section.");

		static CButtonContainer s_BtnRSwap, s_BtnCSwap;
		DoArgonCardRowKey(&Card, "argon_tas_swap_part", "Swap Part Key", "Клавиша переключения части.", &s_BtnRSwap, &s_BtnCSwap, "Switch active part or pair.");

		static CButtonContainer s_BtnRRewind, s_BtnCRewind;
		DoArgonCardRowKey(&Card, "argon_tas_rewind", "Rewind Key", "Клавиша отката записи назад.", &s_BtnRRewind, &s_BtnCRewind, "Rewind ticks.");

		static CButtonContainer s_BtnRForward, s_BtnCForward;
		DoArgonCardRowKey(&Card, "argon_tas_forward", "Forward Key", "Клавиша прокрутки записи вперёд.", &s_BtnRForward, &s_BtnCForward, "Fast forward ticks.");
	}

	// Card 7: Records Manager (7 rows -> 285px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 285.0f, "Records Manager");

		const auto &vRecordNames = Tas.GetRecordNames();
		int CurSelected = Tas.GetSelectedRecordIndex();
		const char *pCurRecordText = (CurSelected >= 0 && CurSelected < (int)vRecordNames.size()) ? vRecordNames[CurSelected].c_str() : (vRecordNames.empty() ? "(No records found)" : "Select record...");

		CUIRect SelectRow, LeftText, ControlRect, TitleRect, SubtitleRect;
		Card.HSplitTop(34.0f, &SelectRow, &Card);
		RenderCardRowDivider(SelectRow);
		SelectRow.Margin(4.0f, &SelectRow);
		SelectRow.VSplitRight(165.0f, &LeftText, &ControlRect);
		ControlRect.HMargin(2.0f, &ControlRect);

		LeftText.HSplitTop(14.0f, &TitleRect, &SubtitleRect);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		Ui()->DoLabel(&TitleRect, "Select record...", 11.5f, TEXTALIGN_ML);
		TextRender()->TextColor(0.60f, 0.62f, 0.66f, 1.0f);
		Ui()->DoLabel(&SubtitleRect, ArgonPickLang("Выбор записи из списка.", "Select a recording from the list."), 9.0f, TEXTALIGN_ML);
		TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);

		CUIRect PrevBtn, NameBtn, NextBtn;
		ControlRect.VSplitLeft(22.0f, &PrevBtn, &ControlRect);
		ControlRect.VSplitRight(22.0f, &NameBtn, &NextBtn);
		static CButtonContainer s_BtnPrevRec, s_BtnCurRec, s_BtnNextRec;
		if(DoButton_Menu(&s_BtnPrevRec, "<", 0, &PrevBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
		{
			if(!vRecordNames.empty())
			{
				int NewIdx = (CurSelected <= 0) ? (int)vRecordNames.size() - 1 : CurSelected - 1;
				Tas.SetSelectedRecordIndex(NewIdx);
			}
		}
		if(DoButton_Menu(&s_BtnCurRec, pCurRecordText, 0, &NameBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
		{
			if(!vRecordNames.empty())
			{
				int NewIdx = (CurSelected + 1) % (int)vRecordNames.size();
				Tas.SetSelectedRecordIndex(NewIdx);
			}
		}
		if(DoButton_Menu(&s_BtnNextRec, ">", 0, &NextBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
		{
			if(!vRecordNames.empty())
			{
				int NewIdx = (CurSelected + 1) % (int)vRecordNames.size();
				Tas.SetSelectedRecordIndex(NewIdx);
			}
		}

		static CButtonContainer s_BtnLoadRec, s_BtnDeleteRec;
		DoArgonCardRowButton(&Card, &s_BtnLoadRec, "Load Record", "Load", "Загружает выбранную запись.", "argon_tas_load", "Loads selected record into memory.");
		DoArgonCardRowButton(&Card, &s_BtnDeleteRec, "Delete Record", "Delete", "Удаляет запись из списка.", "argon_tas_delete", "Deletes selected record from disk.");

		DoArgonCardRowEdit(&Card, g_Config.m_ClArgonTasRecordName, sizeof(g_Config.m_ClArgonTasRecordName), "Name...", "Имя записи при сохранении.", "Filename to save current recording.");

		static CButtonContainer s_BtnUpdateRec, s_BtnNewRec, s_BtnRefreshRec;
		DoArgonCardRowButton(&Card, &s_BtnUpdateRec, "Update / Shared", "Update / Shared", "Перезаписывает выбранную запись.", "argon_tas_save", "Overwrites selected record.");
		DoArgonCardRowButton(&Card, &s_BtnNewRec, "Save as New", "New", "Сохраняет запись как новую.", "argon_tas_save", "Saves recording to new file.");
		DoArgonCardRowButton(&Card, &s_BtnRefreshRec, "Refresh Records", "Refresh / Refreshing...", "Обновляет список записей.", "argon_tas_refresh", "Refreshes saved records list from disk.");
	}

	// Card 8: Optimize & Fake Aim (4 rows -> 175px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 175.0f, "Optimize & Fake Aim");
		static CButtonContainer s_BtnCleanInputs;
		DoArgonCardRowButton(&Card, &s_BtnCleanInputs, "Clean Inputs", "Clean Inputs", "Убирает из записи лишние нажатия.", "argon_tas_clean_inputs", "Removes redundant inputs and jitter.");

		DoArgonCardRowRadio3(&Card, &g_Config.m_ClArgonTasFakeAimAngles, "Angles", "Чем заменять углы прицела в записи.", "None", "Direct", "Spin", "Fake aim angle mode.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasFakeAimSpinSpeed, -50, 50, "Spin speed", "Скорость вращения прицела.", "", "Aim spin speed multiplier.");

		static CButtonContainer s_BtnFakeAim;
		DoArgonCardRowButton(&Card, &s_BtnFakeAim, "Apply Fake Aim", "Apply Fake Aim", "Применяет фальшивый прицел к записи.", "argon_tas_fake_aim", "Applies fake aim to current part.");
	}

	// Card 9: God Mode (29 rows -> 1015px)
	{
		CUIRect Card = BeginArgonCard(&RightColumn, 1015.0f, "God Mode");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodEnabled, "Enabled", "Включает выдачу способностей в записи.", "Master switch for TAS god mode abilities.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNeverFreeze, "Never freeze", "Тишка не мёрзнет.", "Godmode: never freeze.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodRefillJumps, "Refill air jumps", "Возвращает воздушные прыжки.", "Refills air jumps on command.");
		DoArgonCardRowSlider(&Card, &g_Config.m_ClArgonTasGodJumps, 0, 50, "Jumps (0 = map)", "Число прыжков у тишки.", " jumps", "Custom jumps amount (0 = map default).");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodUnlimitedAmmo, "Unlimited ammo", "Бесконечные патроны.", "Infinite weapon ammunition.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodHammer, "Hammer", "Выдать или отобрать молоток.", "Give hammer weapon.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodGun, "Gun", "Выдать или отобрать пистолет.", "Give pistol weapon.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodShotgun, "Shotgun", "Выдать или отобрать шотган.", "Give shotgun weapon.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodGrenade, "Grenade", "Выдать или отобрать гранатомёт.", "Give grenade weapon.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodLaser, "Laser", "Выдать или отобрать лазер.", "Give laser weapon.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNinja, "Ninja", "Выдать или отобрать ниндзя.", "Give ninja weapon.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodSuper, "Super", "Полёт сквозь блоки.", "Super flight ability.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodInvincible, "Invincible", "Неуязвимость.", "Complete invulnerability.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodJetpack, "Jetpack", "Джетпак: выстрел даёт тягу.", "Jetpack gun flight.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodEndlessHook, "Endless hook", "Бесконечный хук.", "Endless hook reach/duration.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodEndlessJump, "Endless jump", "Бесконечные прыжки.", "Endless air jumps.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodSolo, "Solo", "Соло: без взаимодействия с другими.", "Solo mode.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNoCollision, "No collision", "Без столкновений между тишками.", "Disable tee-to-tee collision.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNoHookHit, "No hook hit", "Хук не цепляет других.", "Hook doesn't grab other players.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNoHammerHit, "No hammer hit", "Молоток не бьёт других.", "Hammer hits ignore players.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNoGrenadeHit, "No grenade hit", "Граната не толкает других.", "Grenade explosion doesn't push others.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNoLaserHit, "No laser hit", "Лазер не задевает других.", "Laser hits ignore players.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodNoShotgunHit, "No shotgun hit", "Шотган не притягивает других.", "Shotgun pull ignores players.");

		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodTelegunGun, "Telegun gun", "Телепорт в точку выстрела пистолета.", "Teleport to gun shot point.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodTelegunGrenade, "Telegun grenade", "Телепорт в точку взрыва гранаты.", "Teleport to grenade explosion point.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodTelegunLaser, "Telegun laser", "Телепорт в точку попадания лазера.", "Teleport to laser hit point.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodDeepFreeze, "Deep freeze", "Глубокая заморозка.", "Deep freeze state.");
		DoArgonCardRowToggle(&Card, &g_Config.m_ClArgonTasGodLiveFreeze, "Live freeze", "Лайв-фриз: движение заблокировано.", "Live freeze state.");

		static CButtonContainer s_BtnApplyGod;
		DoArgonCardRowButton(&Card, &s_BtnApplyGod, "Apply Cheats", "Apply God Mode", "Применяет выбранные чит-команды на сервере.", "argon_tas_god", "Executes God Mode cheat commands.");
	}

	const float RightColumnEndY = RightColumn.y;

	CUIRect ScrollContentRect;
	ScrollContentRect.x = ScrollContentX;
	ScrollContentRect.y = std::max(LeftColumnEndY, RightColumnEndY) + 20.0f;
	ScrollContentRect.w = ScrollContentW;
	ScrollContentRect.h = 0.0f;
	s_ScrollRegion.AddRect(ScrollContentRect);

	BestClientSettingsSearch::ClearActiveScrollRegion(&s_ScrollRegion);
	s_ScrollRegion.End();
}
