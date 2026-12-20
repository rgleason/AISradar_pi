/******************************************************************************
 * $Id:   $
 *
 * Project:  OpenCPN
 * Purpose:  AisView Object
 * Author:   Johan van der Sman
 *
 ***************************************************************************
 *   Copyright (C) 2015 Johan van der Sman                                 *
 *   johan.sman@gmail.com                                                  *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 *                                                                         *
 *   You should have received a copy of the GNU General Public License     *
 *   along with this program; if not, write to the                         *
 *   Free Software Foundation, Inc.,                                       *
 *   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301,  USA.         *
 ***************************************************************************
 *
 */
#include "wx/wx.h"
#include <wx/debug.h>
#include <wx/fileconf.h>
#include <math.h>
#include <algorithm>
#include <cmath>
#include "aisradar_pi.h"
#include "Canvas.h"

#ifdef __OCPN__ANDROID__
#include <QtAndroidExtras/QAndroidJniObject>
#include <QtAndroidExtras/QtAndroid>
#endif

static const double    RangeData[9] = {
    0.25, 0.5, 1, 2, 4, 8, 12, 16, 32
};

enum    Ids { cbRangeId = 10001,
                cbNorthUpId,
                cbBearingLineId,
                tmRefreshId,
                plCanvasId,
};

static const int RESTART  = -1;

//---------------------------------------------------------------------------------------
//          Ais Dialog Implementation
//---------------------------------------------------------------------------------------
IMPLEMENT_CLASS ( AisFrame, wxDialog )

BEGIN_EVENT_TABLE ( AisFrame, wxDialog )

    EVT_CLOSE    ( AisFrame::OnClose )
    EVT_MOVE     ( AisFrame::OnMove )
    EVT_SIZE     ( AisFrame::OnSize )
    EVT_COMBOBOX ( cbRangeId, AisFrame::OnRange)
    EVT_CHECKBOX ( cbNorthUpId, AisFrame::OnNorthUp )
    EVT_CHECKBOX ( cbBearingLineId, AisFrame::OnBearingLine )
    EVT_TIMER    ( tmRefreshId, AisFrame::OnTimer )

END_EVENT_TABLE()

AisFrame::AisFrame()
: pParent(0),
    pPlugIn(0),
    m_Timer(0),
    m_pCanvas(0),
    m_pNorthUp(0),
    m_pRange(0),
    m_pBearingLine(0),
    m_BgColour(),
    m_Ebl(0.0),
    m_Range(0),
    m_pViewState(0),
    m_Scale(1.0)
#ifdef AISVIEW_OWN_DECORATIONS
    , m_pTitleBar(0),
    m_pTitle(0),
    m_pCloseBtn(0),
    m_pGrip(0),
    m_pDragWin(0),
    m_DragMode(DRAG_NONE)
#endif
{
    Init();
}

AisFrame::~AisFrame( ) {
    // Deleted directly by the plugin's DeInit: make sure no timer outlives us
    StopTimer();
    delete m_pViewState;
    m_pViewState = 0;
}


void AisFrame::StopTimer() {
    if (m_Timer) {
        m_Timer->Stop();
        delete m_Timer;
        m_Timer = 0;
    }
}


void AisFrame::SaveState() {
    if (!pPlugIn || !m_pViewState) return;
    pPlugIn->SetAisFrameX(m_pViewState->GetPos().x);
    pPlugIn->SetAisFrameY(m_pViewState->GetPos().y);
    pPlugIn->SetAisFrameSizeX(m_pViewState->GetSize().GetWidth());
    pPlugIn->SetAisFrameSizeY(m_pViewState->GetSize().GetHeight());
}


void AisFrame::Init() {
    GetGlobalColor(_T("DILG1"), &m_BgColour);
    SetBackgroundColour(m_BgColour);
}


bool AisFrame::Create ( wxWindow *parent, aisradar_pi *ppi, wxWindowID id,
                              const wxString& caption,
                              const wxPoint& pos, const wxSize& size )
{
    pParent = parent;
    pPlugIn = ppi;
    m_Scale = AisViewScale(parent);
#ifdef AISVIEW_OWN_DECORATIONS
    // Caption, close box and resize border are drawn by the dialog itself
    long wstyle = ( wxBORDER_SIMPLE | wxCLIP_CHILDREN );
#else
    long wstyle = ( wxSYSTEM_MENU | \
        wxRESIZE_BORDER | \
        wxMAXIMIZE_BOX | \
        wxCLOSE_BOX | \
        wxCAPTION | \
        wxCLIP_CHILDREN );
#endif

//    long wstyle = wxDEFAULT_FRAME_STYLE;
    m_pViewState = new ViewState(pos, size);
    if ( !wxDialog::Create ( parent, id, caption, pos, m_pViewState->GetWindowSize(), wstyle ) ) {
        return false;
    }

    // One base font for every control; children created below inherit it
    m_Font = AisViewFont(this);
    if (m_Font.IsOk()) SetFont(m_Font);

    // Add panel to contents of frame
    wxPanel *panel = new wxPanel(this, plCanvasId );
    panel->SetAutoLayout(true);
    wxBoxSizer *vbox = new wxBoxSizer(wxVERTICAL);
    panel->SetSizer(vbox);
#ifdef AISVIEW_OWN_DECORATIONS
    CreateTitleBar(panel, vbox, caption);
#endif

    // Add Canvas panel to draw upon
    // Use the stored size provided by the pi
    // Create a square box based on the smallest side
    wxBoxSizer *canvas = new wxBoxSizer(wxHORIZONTAL);
    m_pCanvas = new Canvas(panel, this, wxID_ANY, pos, m_pViewState->GetCanvasSize());
    m_pCanvas->SetBackgroundStyle(wxBG_STYLE_CUSTOM);
    wxBoxSizer *cbox = new wxBoxSizer(wxVERTICAL);
    cbox->FitInside(m_pCanvas);
    canvas->Add(m_pCanvas, 1, wxEXPAND);
    int margin = AisScaled(5, m_Scale);
    vbox->Add(canvas, 1, wxALL | wxEXPAND, margin);

    // Add controls
    // One plain row: Range [..] NM  North Up  EBL  (and the resize grip)
    wxBoxSizer *controls = new wxBoxSizer(wxHORIZONTAL);
    wxStaticText *st1 = new wxStaticText(panel,wxID_ANY,_("Range"));
    controls->Add(st1,0,wxRIGHT | wxALIGN_CENTER_VERTICAL,margin);
    m_pRange = new wxComboBox(panel, cbRangeId, wxT(""));
    m_pRange->Append(wxT("0.25"));
    m_pRange->Append(wxT("0.5") );
    m_pRange->Append(wxT("1")   );
    m_pRange->Append(wxT("2")   );
    m_pRange->Append(wxT("4")   );
    m_pRange->Append(wxT("8")   );
    m_pRange->Append(wxT("12")  );
    m_pRange->Append(wxT("16")  );
    m_pRange->Append(wxT("32")  );
    m_pRange->SetSelection(pPlugIn->GetAisRange());
    controls->Add(m_pRange, 0, wxALIGN_CENTER_VERTICAL);

    wxStaticText *st2 = new wxStaticText(panel,wxID_ANY,_("NM"));
    controls->Add(st2,0,wxRIGHT|wxLEFT|wxALIGN_CENTER_VERTICAL,margin);

    m_pNorthUp = new wxCheckBox(panel, cbNorthUpId, _("North Up"));
    m_pNorthUp->SetValue(pPlugIn->GetAisNorthUp());
    controls->Add(m_pNorthUp, 0, wxLEFT|wxALIGN_CENTER_VERTICAL, 2*margin);

    m_pBearingLine = new wxCheckBox(panel, cbBearingLineId, _("EBL"));
    m_pBearingLine->SetValue(false);
    controls->Add(m_pBearingLine, 0, wxLEFT|wxALIGN_CENTER_VERTICAL, 2*margin);
#ifdef AISVIEW_OWN_DECORATIONS
    CreateResizeGrip(panel, controls);
#endif
    vbox->Add(controls, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, margin);

    // Native controls do not always inherit: set the font on each one
    ApplyFont(panel);
#ifdef __OCPN__ANDROID__
    // Finger sized controls, the same height as the Close button
    int touch = std::max(GetCharHeight() * 2, AisScaled(32, m_Scale));
    m_pRange->SetMinSize(wxSize(-1, touch));
    m_pNorthUp->SetMinSize(wxSize(-1, touch));
    m_pBearingLine->SetMinSize(wxSize(-1, touch));
#endif

    // Add timer
    m_Timer = new wxTimer(this, tmRefreshId);
    m_Timer->Start(2000);

    vbox->MyFit(this);

    return true;
}


void AisFrame::SetColourScheme(PI_ColorScheme cs) {
      GetGlobalColor(_T("DILG1"), &m_BgColour);
      SetBackgroundColour(m_BgColour);
#ifdef AISVIEW_OWN_DECORATIONS
      ApplyTitleColours();
#endif
      this->Refresh();
}


void AisFrame::Reopen() {
    if (m_Timer) m_Timer->Start(2000);
    Show();
    Raise();
}


void AisFrame::OnClose ( wxCloseEvent& event ) {
#ifdef __OCPN__ANDROID__
    // On Android only hide the window, as celestial_navigation_pi does.
    // Destroy() is deferred to an idle queue that this plugin's private wx
    // may never run, so the window could outlive the library. The plugin
    // deletes it synchronously in DeInit, and the toolbar shows it again.
    if (m_Timer) m_Timer->Stop();
    SaveState();
    Hide();
    pPlugIn->OnAisFrameHidden();
    return;
#endif
    // Stop timer if still running. Destroy() is deferred, so paint and
    // size events can still arrive: render() checks for the null timer.
    StopTimer();

    // Save window size
    SaveState();

    // Cleanup
    //RequestRefresh(pParent);
    Destroy();
    pPlugIn->OnAisFrameClose();
}


void AisFrame::OnRange ( wxCommandEvent& event ) {
    pPlugIn->SetAisRange(m_pRange->GetSelection());
    this->Refresh();
}



void AisFrame::OnNorthUp ( wxCommandEvent& event ) {
    pPlugIn->SetAisNorthUp(m_pNorthUp->GetValue());
    if (m_pNorthUp->GetValue()) {
        m_Ebl += pPlugIn->GetCog();
    } else {
        m_Ebl -= pPlugIn->GetCog();
    }
    this->Refresh();
}


void AisFrame::OnTimer( wxTimerEvent& event ) {
    this->Refresh();
}


void AisFrame::OnBearingLine( wxCommandEvent& event ) {
    this->Refresh();
}


void AisFrame::OnLeftMouse(const wxPoint &curpos) {
    if (m_pBearingLine->GetValue()) {
        int width      = std::max(m_pCanvas->GetSize().GetWidth(), MinRadius()*2 );
        int height     = std::max(m_pCanvas->GetSize().GetHeight(),MinRadius()*2 );
        wxPoint center(width/2, height/2);
        int dx = curpos.x - center.x;
        int dy = center.y - curpos.y;    // top of screen y=0
        double tmpradius = sqrt((double)(dx*dx)+(double)(dy*dy));
        double angle= dy/tmpradius;
        m_Ebl = asin(angle)*(double)((double)180./(double)3.141592653589);
        if ( dx >= 0 ) {
            m_Ebl = 90 - m_Ebl;
        } else {
            m_Ebl = 360 - (90 - m_Ebl);
        }
        this->Refresh();
    }
}


void AisFrame::OnMove ( wxMoveEvent& event ) {
    wxPoint p = event.GetPosition();

    // Save window position
    m_pViewState->SetPos(wxPoint(p.x, p.y));
    event.Skip();
}


void AisFrame::OnMouseScroll( const int rotation ) {
    int cur = m_pRange->GetSelection();
    if ( rotation > 0 && cur > 0 ) {
        m_pRange->SetSelection(--cur);
    }
    if ( rotation < 0 && cur < int(m_pRange->GetCount()) - 1 ) {
        m_pRange->SetSelection(++cur);
    }
    this->Refresh();
}


void AisFrame::OnSize ( wxSizeEvent& event ) {
    event.Skip();
    if( m_pCanvas )
    {
        wxClientDC dc(m_pCanvas);
        wxSize cs = m_pCanvas->GetClientSize();
        m_pViewState->SetCanvasSize(cs);
        m_pViewState->SetWindowSize(GetSize());
        if (wxWindow::IsShown()) render(dc);
    }
}


void AisFrame::paintEvent(wxPaintEvent & event) {
    wxAutoBufferedPaintDC   dc(m_pCanvas);
    render(dc);
    event.Skip();
}


void AisFrame::render(wxDC& dc)     {
    // Closing (Destroy() pending) or hidden (Android): do not restart the timer
    if (!m_Timer || !IsShown()) return;
    m_Timer->Start(RESTART);
    // Pick up changes of the OpenCPN user interface scale or screen
    m_Scale = AisViewScale(this);
    // Calculate the size based on paint area size, if smaller then the minimum
    // then the default minimum size applies
    int minr   = MinRadius();
    int width  = std::max(m_pCanvas->GetSize().GetWidth(), minr*2 );
    int height = std::max(m_pCanvas->GetSize().GetHeight(),minr*2 );
    wxSize       size(width, height);
    wxPoint      center(width/2, height/2);
    int radius = std::max((std::min(width,height)/2),minr);

    //    m_pCanvas->SetBackgroundColour (m_BgColour);
    renderRange(dc, center, size, radius);
    ArrayOfPlugIn_AIS_Targets *AisTargets = pPlugIn->GetAisTargets();
    if ( AisTargets->GetCount() > 0 ) {
        renderBoats(dc, center, size, radius, AisTargets);
    }
}


void AisFrame::TrimAisField(wxString *fld) {
    assert(fld);
    while (fld->Right(1)=='@' || fld->Right(1)==' ') {
        fld->RemoveLast();
    }
}


void AisFrame::renderBoats(wxDC& dc, wxPoint &center, wxSize &size, int radius, ArrayOfPlugIn_AIS_Targets *AisTargets ) {
    // Determine orientation
    double offset=pPlugIn->GetCog();
    if (m_pNorthUp->GetValue()) {
        offset=0;
    }

    // Get display settings
    bool   m_ShowMoored=pPlugIn->ShowMoored();
    double m_MooredSpeed=pPlugIn->GetMooredSpeed();
    bool   m_ShowCogArrows=pPlugIn->ShowCogArrows();
    int    m_CogArrowMinutes=pPlugIn->GetCogArrowMinutes();

    // Show other boats and base stations
    Target                                dt;
    PlugIn_AIS_Target                    *t;
    ArrayOfPlugIn_AIS_Targets::iterator   it;
    wxString  Name;

    // Set generic details for all targets
    dt.SetCanvas(center,radius, m_BgColour);
    dt.SetScale(m_Scale);
    // Target names a little smaller than the other text, never below 8 pt
    if (m_Font.IsOk()) {
        wxFont label = m_Font;
        label.SetPointSize(std::max(8, wxRound(m_Font.GetPointSize() * 0.85)));
        dt.SetLabelFont(label);
    }
    dt.SetNavDetails(RangeData[m_pRange->GetSelection()], offset, m_ShowCogArrows, m_CogArrowMinutes);

    for( it = (*AisTargets).begin(); it != (*AisTargets).end(); ++it ) {
        t        = *it;
        // Only display well defined targets
        if (t->Range_NM>0.0 && t->Brg>0.0) {
            if (m_ShowMoored
                || t->Class == AIS_BASE
                ||(!m_ShowMoored && t->SOG > m_MooredSpeed)
            ) {
                Name     = wxString::From8BitData(t->ShipName);
                TrimAisField(&Name);
                dt.SetState(t->MMSI, Name, t->Range_NM, t->Brg, t->COG, t->SOG, t->HDG,
                    (ais_transponder_class) t->Class, (ais_nav_status) t->NavStatus, t->alarm_state, t->ROTAIS
                );
                dt.Render(dc);
            }
        }
    }
}

void AisFrame::renderRange(wxDC& dc, wxPoint &center, wxSize &size, int radius) {
    // Draw the circles
    dc.SetBackground(wxBrush(m_BgColour));
    dc.Clear();
    dc.SetBrush(wxBrush(wxColour(0,0,0),wxBRUSHSTYLE_TRANSPARENT));
    int thin   = AisScaled(1, m_Scale);
    int thick  = AisScaled(2, m_Scale);
    int margin = AisScaled(TEXT_MARGIN, m_Scale);
    dc.SetPen( wxPen( wxColor(128,128,128), thin, wxPENSTYLE_SOLID ) );
    dc.DrawCircle( center, radius);
    dc.SetPen( wxPen( wxColor(128,128,128), thin, wxPENSTYLE_DOT ) );
    dc.DrawCircle( center, radius*0.75 );
    dc.DrawCircle( center, radius*0.50 );
    dc.DrawCircle( center, radius*0.25 );
    dc.SetPen( wxPen( wxColor(128,128,128), thick, wxPENSTYLE_SOLID ) );
    dc.DrawCircle( center, AisScaled(10, m_Scale) );

    // Draw the crosshairs
    dc.SetPen( wxPen( wxColor(128,128,128), thin, wxPENSTYLE_DOT ) );
    dc.DrawLine( size.GetWidth()/2,0, size.GetWidth()/2, size.GetHeight());
    dc.DrawLine( 0,size.GetHeight()/2, size.GetWidth(), size.GetHeight()/2);

    // Draw the range description: radar text uses the window's base font,
    // the same size as the controls below it
    if (m_Font.IsOk()) dc.SetFont(m_Font);
    float Range=RangeData[m_pRange->GetSelection()];
    dc.DrawText(wxString::Format(wxT("%s %2.2f"), _("Range"),Range  ), margin, 0);

    // Draw the orientation info
    int w = size.GetWidth();
    int h = size.GetHeight();
    wxCoord tw, th;
    wxString dir;
    if (m_pNorthUp->GetValue()) {
        dir=_("North Up");
        // Draw north, east, south and west indicators
        dc.SetTextForeground(wxColour(128,128,128));
        dc.GetTextExtent(_("N"), &tw, &th);
        dc.DrawText(_("N"), w/2 + margin, 0);
        dc.GetTextExtent(_("S"), &tw, &th);
        dc.DrawText(_("S"), w/2 + margin, h - th);
        dc.GetTextExtent(_("W"), &tw, &th);
        dc.DrawText(_("W"), margin, h/2 - th);
        dc.GetTextExtent(_("E"), &tw, &th);
        dc.DrawText(_("E"), w - margin - tw, h/2 - th);
    } else {
        dir=_("Course Up");
        // Display our own course at to top
        double offset=pPlugIn->GetCog();
        dc.SetTextForeground(wxColour(128,128,128));
        wxString cog = wxString::Format(_T("%3.0f\u00B0"),offset);
        dc.GetTextExtent(cog, &tw, &th);
        dc.DrawText(cog, w/2 - tw/2, 0);
    }
    dc.SetTextForeground(wxColour(0,0,0));
    dc.GetTextExtent(dir, &tw, &th);
    dc.DrawText(dir, w - tw - margin, 0);
    if (m_pBearingLine->GetValue()) {
        // Display and estimated bearing line
        int x = center.x;
        int y = center.y;
        double angle = m_Ebl *(double)((double)3.141592653589/(double)180.);
        int ext = AisScaled(20, m_Scale);
        x += sin(angle) * (radius + ext);
        y -= cos(angle) * (radius + ext);
        dc.DrawLine(center.x, center.y, x, y);
        int tx = center.x + sin(angle) * (radius - ext) - dc.GetCharWidth() * 1.5;
        int ty = center.y - cos(angle) * (radius - ext);
        double offset=0.;
        if ( !m_pNorthUp->GetValue() ) {
            offset = pPlugIn->GetCog();
        }
        dc.SetTextForeground(wxColour(128,128,128));
        dc.DrawText(wxString::Format(_T("%3.1d\u00B0"),(int)(m_Ebl+offset)%360),tx,ty);
    }
}


#ifdef AISVIEW_OWN_DECORATIONS
//---------------------------------------------------------------------------------------
//          Self drawn window decorations (Android)
//---------------------------------------------------------------------------------------
void AisFrame::CreateTitleBar(wxWindow *parent, wxSizer *sizer, const wxString& caption) {
    // Size everything for a finger, based on the font height
    int ch = GetCharHeight();
    // At least 2 lines of text high and about 8 mm on a phone
    int btn = std::max(ch * 2, AisScaled(32, m_Scale));

    m_pTitleBar = new wxPanel(parent, wxID_ANY);
    wxBoxSizer *tbox = new wxBoxSizer(wxHORIZONTAL);
    m_pTitleBar->SetSizer(tbox);

    // Caption on the left, "Close" (normal font) at the right
    m_pTitle = new wxStaticText(m_pTitleBar, wxID_ANY, caption);
    tbox->Add(m_pTitle, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, ch);

    m_pCloseBtn = new wxButton(m_pTitleBar, wxID_ANY, _("Close"));
    m_pCloseBtn->SetMinSize(wxSize(-1, btn));
    m_pCloseBtn->Bind(wxEVT_BUTTON, &AisFrame::OnCloseButton, this);
    tbox->Add(m_pCloseBtn, 0, wxALIGN_CENTER_VERTICAL | wxALL, 2);
    tbox->SetMinSize(wxSize(-1, btn + 4));

    // Drag the title bar (or its text) to move the dialog
    wxWindow *drag[] = { m_pTitleBar, m_pTitle };
    for (wxWindow *w : drag) {
        w->Bind(wxEVT_LEFT_DOWN, &AisFrame::OnDragStart, this);
        w->Bind(wxEVT_MOTION, &AisFrame::OnDragMotion, this);
        w->Bind(wxEVT_LEFT_UP, &AisFrame::OnDragEnd, this);
        w->Bind(wxEVT_MOUSE_CAPTURE_LOST, &AisFrame::OnDragLost, this);
    }

    ApplyTitleColours();
    sizer->Add(m_pTitleBar, 0, wxEXPAND);
}


void AisFrame::CreateResizeGrip(wxWindow *parent, wxSizer *sizer) {
    int sz = std::max(GetCharHeight() * 2, AisScaled(32, m_Scale));
    m_pGrip = new wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(sz, sz));
    m_pGrip->SetMinSize(wxSize(sz, sz));
    m_pGrip->SetCursor(wxCursor(wxCURSOR_SIZENWSE));
    m_pGrip->Bind(wxEVT_PAINT, &AisFrame::OnGripPaint, this);
    m_pGrip->Bind(wxEVT_LEFT_DOWN, &AisFrame::OnDragStart, this);
    m_pGrip->Bind(wxEVT_MOTION, &AisFrame::OnDragMotion, this);
    m_pGrip->Bind(wxEVT_LEFT_UP, &AisFrame::OnDragEnd, this);
    m_pGrip->Bind(wxEVT_MOUSE_CAPTURE_LOST, &AisFrame::OnDragLost, this);
    // At the end of the controls row, in the bottom right corner
    sizer->AddStretchSpacer(1);
    sizer->Add(m_pGrip, 0, wxALIGN_BOTTOM);
}


void AisFrame::ApplyTitleColours() {
    if (!m_pTitleBar) return;
    wxColour bar, txt;
    GetGlobalColor(_T("DILG2"), &bar);
    GetGlobalColor(_T("UITX1"), &txt);
    m_pTitleBar->SetBackgroundColour(bar);
    m_pTitle->SetForegroundColour(txt);
    m_pTitleBar->Refresh();
}


void AisFrame::OnCloseButton( wxCommandEvent& event ) {
    Close();
}


void AisFrame::OnDragStart( wxMouseEvent& event ) {
    wxWindow *w = wxDynamicCast(event.GetEventObject(), wxWindow);
    if (!w) return;
    m_pDragWin        = w;
    m_DragMode        = (w == m_pGrip) ? DRAG_RESIZE : DRAG_MOVE;
    // Screen coordinates, so moving the window does not disturb the delta
    m_DragStartScreen = w->ClientToScreen(event.GetPosition());
    m_DragStartPos    = GetPosition();
    m_DragStartSize   = GetSize();
    if (!w->HasCapture()) w->CaptureMouse();
}


void AisFrame::OnDragMotion( wxMouseEvent& event ) {
    if (m_DragMode == DRAG_NONE || !m_pDragWin || !event.LeftIsDown()) {
        event.Skip();
        return;
    }
    wxPoint now   = m_pDragWin->ClientToScreen(event.GetPosition());
    wxPoint delta = now - m_DragStartScreen;
    if (m_DragMode == DRAG_MOVE) {
        wxPoint p = m_DragStartPos + delta;
        // Keep the title bar reachable
        p.x = std::max(p.x, 0);
        p.y = std::max(p.y, 0);
        Move(p);
    } else {
        int minw = MinRadius() + 2 * AisScaled(SPACER_MARGIN, m_Scale);
        int minh = MinRadius() + 2 * AisScaled(SPACER_MARGIN, m_Scale);
        wxSize s(std::max(m_DragStartSize.GetWidth()  + delta.x, minw),
                 std::max(m_DragStartSize.GetHeight() + delta.y, minh));
        SetSize(s);
        Layout();
        Refresh();
    }
}


void AisFrame::OnDragEnd( wxMouseEvent& event ) {
    if (m_pDragWin && m_pDragWin->HasCapture()) m_pDragWin->ReleaseMouse();
    m_pDragWin = 0;
    m_DragMode = DRAG_NONE;
}


void AisFrame::OnDragLost( wxMouseCaptureLostEvent& event ) {
    m_pDragWin = 0;
    m_DragMode = DRAG_NONE;
}


void AisFrame::OnGripPaint( wxPaintEvent& event ) {
    wxPaintDC dc(m_pGrip);
    wxSize s = m_pGrip->GetClientSize();
    wxColour c;
    GetGlobalColor(_T("UITX1"), &c);
    dc.SetPen(wxPen(c, AisScaled(2, m_Scale)));
    // Three diagonal lines in the bottom right corner
    for (int i = 1; i <= 3; i++) {
        int d = i * s.GetWidth() / 4;
        dc.DrawLine(s.GetWidth() - d, s.GetHeight() - 2, s.GetWidth() - 2, s.GetHeight() - d);
    }
}
#endif


//---------------------------------------------------------------------------------------
//          Screen scaling
//---------------------------------------------------------------------------------------
double AisViewScale(wxWindow *win) {
    double scale = 1.0;
#ifdef __OCPN__ANDROID__
    // OpenCPN's toolbar scale already combines the screen density with
    // the user's scale setting, sized so tools are about 9 mm.
    scale = GetOCPNGUIToolScaleFactor_PlugIn();
#else
    // OS display scaling (e.g. Windows 150%). Identity where wx already
    // works in DPI independent units (macOS, GTK3).
  #if wxCHECK_VERSION(3,1,0)
    if (win) scale = win->FromDIP(1000) / 1000.0;
  #endif
    // The user's "User Interface scale factor" in OpenCPN options
    double base = GetOCPNGUIToolScaleFactor_PlugIn(0);
    if (base > 0.0) scale *= GetOCPNGUIToolScaleFactor_PlugIn() / base;
#endif
    if (!(scale > 0.0)) scale = 1.0;        // also catches NaN
    return std::min(std::max(scale, 0.5), 6.0);
}


int AisScaled(double design_px, double scale) {
    return std::max(1, wxRound(design_px * scale));
}


int AisFrame::MinRadius() {
    // Scale the minimum radius, but keep the radar on a small screen
    int dw, dh;
    ::wxDisplaySize(&dw, &dh);
    int limit = std::min(dw, dh) * 2 / 5;
    int r = AisScaled(MIN_RADIUS, m_Scale);
    if (limit > 0) r = std::min(r, limit);
    return std::max(r, 50);
}


//---------------------------------------------------------------------------------------
//          Fonts
//---------------------------------------------------------------------------------------
#ifdef __OCPN__ANDROID__
// 16 pt scaled by the Android "Font size" setting (scaledDensity/density),
// exactly as celestial_navigation_pi's CN_FontPointSize().
static int AndroidFontPointSize(int base = 16) {
    const auto resources = QtAndroid::androidActivity().callObjectMethod(
        "getResources", "()Landroid/content/res/Resources;");
    const auto metrics = resources.callObjectMethod(
        "getDisplayMetrics", "()Landroid/util/DisplayMetrics;");
    if (!metrics.isValid()) return base;
    const float density = metrics.getField<jfloat>("density");
    const float scaled = metrics.getField<jfloat>("scaledDensity");
    return density > 0 ? std::max(base, (int)std::lround(base * scaled / density)) : base;
}
#endif


wxFont AisViewFont(wxWindow *win) {
    wxFont font = win ? win->GetFont() : wxFont();
    if (!font.IsOk()) font = wxFont(wxFontInfo(10));
#ifdef __OCPN__ANDROID__
    // Built from this plugin's own wx (no host font objects on Android)
    font.SetPointSize(AndroidFontPointSize());
#else
    // The user's OpenCPN "Dialog" font, as most plugins use
    wxFont *dlg = GetOCPNScaledFont_PlugIn(wxGetTranslation(wxS("Dialog")), 0);
    if (dlg && dlg->IsOk()) font = *dlg;
#endif
    return font;
}


void AisFrame::ApplyFont(wxWindow *win) {
    if (!m_Font.IsOk() || !win) return;
    win->SetFont(m_Font);
    for (wxWindowList::compatibility_iterator node = win->GetChildren().GetFirst();
         node; node = node->GetNext()) {
        ApplyFont(node->GetData());
    }
}
