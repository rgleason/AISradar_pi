/******************************************************************************
 * $Id:  $
 *
 * Project:  OpenCPN
 * Purpose:  Ais view Plugin 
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
 */

#ifndef _AISVIEW_H_
#define _AISVIEW_H_

#include "wx/wxprec.h"
#include "wx/dcbuffer.h"
#include "Target.h"

#ifndef  WX_PRECOMP
  #include "wx/wx.h"
#endif //precompiled headers

#define ID_OK                       10001
#define MIN_RADIUS                  150
#define TEXT_MARGIN                 5
#define SPACER_MARGIN               5

// Screen scale factor for the radar drawing: 1.0 is the original design at
// 96 dpi. Follows the OS display scaling (desktop), the screen density
// (Android) and the user's OpenCPN "User Interface scale factor".
double AisViewScale(wxWindow *win);
// Round a design size in pixels to screen pixels, never below 1
int    AisScaled(double design_px, double scale);
// The one base font for all text in the AIS window (controls and radar).
// Android: 16 pt times the user's Android text size setting, as in
// celestial_navigation_pi. Desktop: OpenCPN's "Dialog" font.
wxFont AisViewFont(wxWindow *win);

// On Android (wxQt) there is no window manager: top-level dialogs get no
// title bar, close box or resize border. Draw our own there.
#if defined(__OCPN__ANDROID__) && !defined(AISVIEW_OWN_DECORATIONS)
    #define AISVIEW_OWN_DECORATIONS
#endif
#ifdef WIN32
    #define   MyFit(a)    Fit(a)
#else
    #define   MyFit(a)    FitInside(a)
#endif

class aisradar_pi;

class ViewState {
public:
    ViewState (const wxPoint& p, const wxSize& s) : Pos(p), Size(s) {};
    wxPoint  GetPos() { return Pos; }
    wxSize    GetWindowSize() { 
#ifdef WIN32
        return wxDefaultSize;
#else
        return Size; 
#endif
}
    wxSize   GetCanvasSize() {
#ifdef WIN32
        return Size;
#else
        return wxDefaultSize;
#endif
    }
    wxSize   GetSize() { return Size; }
    void     SetPos(const wxPoint& p) { Pos=p; }
    void     SetWindowSize(const wxSize& s) { 
#ifndef WIN32
        Size=s; 
#endif
    }
    void     SetCanvasSize(const wxSize& s) { 
#ifdef WIN32
        Size=s; 
#endif
    }

private:
    wxPoint    Pos;
    wxSize    Size;
};

//----------------------------------------------------------------------------------------------------------
//    AIS View Specification
//----------------------------------------------------------------------------------------------------------
class AisFrame: public wxDialog
{
    DECLARE_CLASS( AisFrame )
    DECLARE_EVENT_TABLE()

public:
    AisFrame( );
    ~AisFrame( );
    void Init();
    void Config(int min_radius);
    bool Create(  wxWindow *parent, aisradar_pi *ppi, wxWindowID id = wxID_ANY,
    const wxString& caption = _("Ais Display"), 
    const wxPoint& pos = wxDefaultPosition,
    const wxSize& size = wxDefaultSize );
    void SetColourScheme(PI_ColorScheme cs);
    void OnLeftMouse( const wxPoint &curpos );
    void OnMouseScroll( const int rotation );
    void paintEvent( wxPaintEvent& event );
    void SaveState();                 // hand position and size to the plugin
    void Reopen();                    // show again after a hide (Android)
    void StopTimer();

private:
    void OnClose(wxCloseEvent& event);
    void OnRange( wxCommandEvent& event );
    void OnNorthUp( wxCommandEvent& event );
    void OnBearingLine( wxCommandEvent& event );
    void OnTimer( wxTimerEvent& event );
    void OnMove( wxMoveEvent& event );
    void OnSize( wxSizeEvent& event );
    void render( wxDC& dc );
    void renderRange( wxDC& dc, wxPoint &center, wxSize &size, int radius );
    void renderBoats(wxDC& dc, wxPoint &center, wxSize &size, int radius, ArrayOfPlugIn_AIS_Targets *AisTargets );
    void TrimAisField(wxString *fld);
    int  MinRadius();
    void ApplyFont(wxWindow *win);
    
    //    Data
    wxWindow               *pParent;
    aisradar_pi            *pPlugIn;
    wxTimer                *m_Timer;
    wxPanel                *m_pCanvas;
    wxCheckBox             *m_pNorthUp;
    wxComboBox             *m_pRange;
    wxCheckBox             *m_pBearingLine;
    wxColor                 m_BgColour;
    double                  m_Ebl;
    int                     m_Range;
    ViewState              *m_pViewState;
    double                  m_Scale;
    wxFont                  m_Font;

#ifdef AISVIEW_OWN_DECORATIONS
    void CreateTitleBar(wxWindow *parent, wxSizer *sizer, const wxString& caption);
    void CreateResizeGrip(wxWindow *parent, wxSizer *sizer);
    void OnCloseButton( wxCommandEvent& event );
    void OnDragStart( wxMouseEvent& event );
    void OnDragMotion( wxMouseEvent& event );
    void OnDragEnd( wxMouseEvent& event );
    void OnDragLost( wxMouseCaptureLostEvent& event );
    void OnGripPaint( wxPaintEvent& event );
    void ApplyTitleColours();

    enum DragMode { DRAG_NONE, DRAG_MOVE, DRAG_RESIZE };
    wxPanel                *m_pTitleBar;
    wxStaticText           *m_pTitle;
    wxButton               *m_pCloseBtn;
    wxPanel                *m_pGrip;
    wxWindow               *m_pDragWin;
    DragMode                m_DragMode;
    wxPoint                 m_DragStartScreen;
    wxPoint                 m_DragStartPos;
    wxSize                  m_DragStartSize;
#endif
};

#endif
