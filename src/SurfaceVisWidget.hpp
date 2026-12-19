/*
 * surfaceVisWidget.hpp
 *
 * This widget provides the UI options for the surface visualization.
 *
 *  Created 2024
 *      Author: Dennis Luebke
 */

#ifndef SURFACE_VIS_WIDGET_H
#define SURFACE_VIS_WIDGET_H

#include <BaseOptionsWidget.hpp>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>

class SurfaceVisWidget : public BaseOptionsWidget {
  Q_OBJECT

public:
  SurfaceVisWidget(QWidget *parent);
  void update();

  QComboBox surfaceVisComboBox;
  QLabel transparencyLabel;
  QSlider transparencySlider;  // 0 = opaque, 100 = invisible
  QPushButton surfaceColorButton;
  QPushButton surfaceWireframeColorButton;
  QPushButton checkSurfaceButton;
};

#endif // SURFACE_VIS_WIDGET_H
