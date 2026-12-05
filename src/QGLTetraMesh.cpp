/*
 * QGLTetraMesh.cpp
 *
 *  Created on: Sep 11, 2011
 *      Author: Dennis Luebke
 */

#include "QGLTetraMesh.hpp"

#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QtmGLViewer/Camera.hpp>
#include <QtmGLViewer/MeshData.hpp>
#include <algorithm>

#include "TetraMeshTools/TriMeshLoader.h"
#include "TetraMeshTools/TriMeshWriter.h"
#include "GMSHWrapper.h"
#include "TetgenWrapper.h"
#include "Timer.h"

// The mesh containers are uploaded to the GPU without conversion.
static_assert(sizeof(Vec3f) == 3 * sizeof(float), "Vec3f must be 3 floats");
static_assert(sizeof(Edge) == 2 * sizeof(uint32_t), "Edge must be 2 indices");
static_assert(sizeof(Triangle) == 3 * sizeof(uint32_t),
              "Triangle must be 3 indices");

namespace {

/// Instanced tetrahedron shader: every instance is one tetrahedron given by
/// its 4 corners, drawn as 12 vertices (4 faces) shrunk towards the
/// centroid. Tetrahedra whose centroid is outside the cutplane range are
/// collapsed outside the clip volume.
const char *kTetraVertexShader = R"(#version 330 core
layout(location = 0) in vec3 a_v0;
layout(location = 1) in vec3 a_v1;
layout(location = 2) in vec3 a_v2;
layout(location = 3) in vec3 a_v3;
// -1 for boundary tetrahedra, else 0 (outermost) .. 1 (deepest)
layout(location = 4) in float a_depth;
uniform mat4 u_model;
uniform mat4 u_view;
uniform mat4 u_projection;
uniform mat3 u_normalMatrix;
uniform vec3 u_cutMin;
uniform vec3 u_cutMax;
uniform float u_shrink;
out vec3 v_normal;
flat out float v_depth;
// faces as in the original immediate mode code, and the vertex opposite to
// each face
const int faces[12] = int[12](0, 3, 2, 3, 1, 2, 1, 0, 2, 0, 1, 3);
const int opposite[4] = int[4](1, 0, 3, 2);
void main() {
  vec3 v[4] = vec3[4](a_v0, a_v1, a_v2, a_v3);
  vec3 center = 0.25 * (v[0] + v[1] + v[2] + v[3]);
  v_depth = a_depth;
  if (any(lessThan(center, u_cutMin)) ||
      any(greaterThan(center, u_cutMax))) {
    v_normal = vec3(0.0, 0.0, 1.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
  }
  int face = gl_VertexID / 3;
  int corner = gl_VertexID % 3;
  vec3 a = v[faces[face * 3]];
  vec3 b = v[faces[face * 3 + 1]];
  vec3 c = v[faces[face * 3 + 2]];
  vec3 n = cross(b - a, c - a);
  // make the face point outwards regardless of the tetra orientation
  if (dot(n, v[opposite[face]] - a) > 0.0) {
    n = -n;
    if (corner == 1) corner = 2;
    else if (corner == 2) corner = 1;
  }
  vec3 p = corner == 0 ? a : (corner == 1 ? b : c);
  p = center + (p - center) * u_shrink;
  v_normal = u_normalMatrix * normalize(n);
  gl_Position = u_projection * u_view * u_model * vec4(p, 1.0);
}
)";

const char *kTetraFragmentShader = R"(
in vec3 v_normal;
flat in float v_depth;
uniform vec3 u_color;
uniform vec3 u_outerColor;
uniform vec3 u_innerColor;
uniform bool u_depthColoring;
out vec4 fragColor;
void main() {
  vec3 n = gl_FrontFacing ? v_normal : -v_normal;
  vec3 color = (u_depthColoring && v_depth >= 0.0)
                   ? mix(u_outerColor, u_innerColor, v_depth)
                   : u_color;
  fragColor = vec4(qtmHeadlight(n, color, 0.6, 50.0), 1.0);
}
)";

QColor toQColor(const Vec3f &c) { return QColor::fromRgbF(c.x, c.y, c.z); }

QVector3D toQVector(const Vec3f &v) { return QVector3D(v.x, v.y, v.z); }

/// Per tetrahedron: -1 if it has a face on the mesh boundary, otherwise its
/// face-neighbor distance from the boundary tetrahedra, normalized so the
/// first interior layer is 0 and the deepest layer is 1.
std::vector<float> ComputeTetraDepths(const std::vector<Tetrahedron> &tetras) {
  struct Face {
    unsigned int v[3];
    unsigned int tetra;
    bool operator<(const Face &o) const {
      return std::lexicographical_compare(v, v + 3, o.v, o.v + 3);
    }
    bool SameAs(const Face &o) const {
      return v[0] == o.v[0] && v[1] == o.v[1] && v[2] == o.v[2];
    }
  };
  const size_t n = tetras.size();
  std::vector<Face> faces;
  faces.reserve(n * 4);
  for (size_t i = 0; i < n; ++i) {
    for (int k = 0; k < 4; ++k) {
      Face f;
      int j = 0;
      for (int c = 0; c < 4; ++c)
        if (c != k) f.v[j++] = tetras[i].index[c];
      std::sort(f.v, f.v + 3);
      f.tetra = unsigned(i);
      faces.push_back(f);
    }
  }
  std::sort(faces.begin(), faces.end());

  std::vector<std::vector<unsigned int>> neighbors(n);
  std::vector<int> depth(n, -1);
  std::vector<unsigned int> queue;
  for (size_t i = 0; i < faces.size();) {
    size_t j = i + 1;
    while (j < faces.size() && faces[j].SameAs(faces[i])) ++j;
    if (j - i == 1) {
      if (depth[faces[i].tetra] != 0) {
        depth[faces[i].tetra] = 0;
        queue.push_back(faces[i].tetra);
      }
    } else {
      for (size_t a = i; a < j; ++a)
        for (size_t b = i; b < j; ++b)
          if (a != b) neighbors[faces[a].tetra].push_back(faces[b].tetra);
    }
    i = j;
  }

  int maxDepth = 0;
  for (size_t q = 0; q < queue.size(); ++q) {
    const unsigned int t = queue[q];
    for (unsigned int nb : neighbors[t]) {
      if (depth[nb] < 0) {
        depth[nb] = depth[t] + 1;
        maxDepth = std::max(maxDepth, depth[nb]);
        queue.push_back(nb);
      }
    }
  }

  std::vector<float> result(n);
  for (size_t i = 0; i < n; ++i) {
    if (depth[i] <= 0)
      result[i] = -1.0f;
    else
      result[i] = maxDepth > 1 ? float(depth[i] - 1) / float(maxDepth - 1) : 0.0f;
  }
  return result;
}

const float *toFloats(const std::vector<Vec3f> &v) { return &v[0].x; }

/// true if all tetrahedron indices refer to existing vertices. Invalid
/// indices (e.g. from a corrupt file) would crash the topology generation
/// and the GPU upload.
bool TetraIndicesValid(const std::vector<Vec3f> &verts,
                       const std::vector<Tetrahedron> &tetras) {
  for (const Tetrahedron &t : tetras) {
    for (int k = 0; k < 4; ++k) {
      if (t.index[k] >= verts.size()) return false;
    }
  }
  return true;
}

/// Some mesh generators (e.g. fTetWild) use the opposite vertex order, so all
/// tetrahedra have negative volume; a single inverted tet does not count.
bool HasNegativeOrientation(const std::vector<Vec3f> &verts,
                            const std::vector<Tetrahedron> &tetras) {
  double volume = 0.0;
  for (const Tetrahedron &t : tetras) {
    const Vec3f &a = verts[t.index[0]];
    volume += (verts[t.index[1]] - a).dot((verts[t.index[2]] - a).cross(verts[t.index[3]] - a));
  }
  return volume < 0.0;
}

void FlipOrientation(std::vector<Tetrahedron> &tetras) {
  for (Tetrahedron &t : tetras) std::swap(t.index[2], t.index[3]);
}

}  // namespace

QGLTetraMesh::QGLTetraMesh()
    : drawSolid(false),
      drawTetraMesh(false),
      drawTetraSurface(false),
      drawTriangleMesh(true),
      isReady(false),
      showBoundingBox(false),
      bboxMode(0),
      drawTetraSolid(true),
      drawTetraWireframe(true),
      surfaceMode(0),
      octreeMode(0),
      xLowerThreshold(0.0f),
      xUpperThreshold(1.0f),
      yLowerThreshold(0.0f),
      yUpperThreshold(1.0f),
      zLowerThreshold(0.0f),
      zUpperThreshold(1.0f),
      surfaceDirty(true),
      tetraDirty(true),
      boundingVolumeDirty(true),
      octreeDirty(true),
      boundingVolumeBufferMode(-1),
      octreeBufferMode(-1) {
  top = NULL;
  surf = NULL;
  surfaceColorSolid = Vec4f(0.3f, 0.3f, 0.3f, 1.0f);
  tetraColorSolid = Vec3f(0.5f, 0.5f, 0.1f);
  tetraColorOuter = Vec3f(0.85f, 0.35f, 0.15f);
  tetraColorInner = Vec3f(0.15f, 0.35f, 0.85f);
  tetraDepthColoring = true;
  surfaceColorWireframe = Vec3f(0.1f, 0.6f, 0.1f);
  tetraColorWireframe = Vec3f(0.2f, 0.2f, 0.6f);
  oct = NULL;
}

QGLTetraMesh::~QGLTetraMesh() {
  isReady = false;
  ClearAll();
}

void QGLTetraMesh::ClearAll() {
  // the octree references the surface mesh, so it has to go first
  delete oct;
  oct = NULL;
  delete top;
  top = NULL;
  delete surf;
  surf = NULL;
  surfaceTransform.Clear();
  surfacePreviewing = false;
  committedModel.setToIdentity();
  MarkGeometryDirty();
}

void QGLTetraMesh::InitGL() {
  const QString fragment = QStringLiteral("#version 330 core\n") +
                           QString::fromLatin1(qtm::RenderContext::lightingGlsl()) +
                           QString::fromLatin1(kTetraFragmentShader);
  tetraProgram = std::make_unique<QOpenGLShaderProgram>();
  if (!tetraProgram->addShaderFromSourceCode(QOpenGLShader::Vertex,
                                             kTetraVertexShader) ||
      !tetraProgram->addShaderFromSourceCode(QOpenGLShader::Fragment,
                                             fragment) ||
      !tetraProgram->link()) {
    std::cerr << "Error building tetrahedron shader: "
              << tetraProgram->log().toStdString() << std::endl;
    tetraProgram.reset();
  }
  MarkGeometryDirty();
}

void QGLTetraMesh::CleanupGL() {
  surfaceSolidBuffer.destroy();
  surfaceWireframeBuffer.destroy();
  tetraSolidBuffer.destroy();
  tetraWireframeBuffer.destroy();
  boundingVolumeBuffer.destroy();
  octreeBuffer.destroy();
  tetraProgram.reset();
  MarkGeometryDirty();
}

void QGLTetraMesh::MarkGeometryDirty() {
  surfaceDirty = true;
  tetraDirty = true;
  boundingVolumeDirty = true;
  octreeDirty = true;
}

void QGLTetraMesh::UpdateSurfaceBuffers() {
  surfaceDirty = false;
  if (surf == NULL || surf->GetVertices().empty()) {
    surfaceSolidBuffer.destroy();
    surfaceWireframeBuffer.destroy();
    return;
  }
  const std::vector<Vec3f> &vertices = surf->GetVertices();
  const std::vector<Vec3f> &normals = surf->GetNormals();
  const std::vector<Triangle> &triangles = surf->GetTriangles();
  const std::vector<Edge> &edges = surf->GetEdges();
  const int numVertices = int(vertices.size());

  surfaceSolidBuffer.setPrimitive(GL_TRIANGLES);
  surfaceSolidBuffer.setAttribute(qtm::MeshBuffer::Position,
                                  toFloats(vertices), numVertices);
  if (normals.size() == vertices.size())
    surfaceSolidBuffer.setAttribute(qtm::MeshBuffer::Normal, toFloats(normals),
                                    numVertices);
  else
    surfaceSolidBuffer.removeAttribute(qtm::MeshBuffer::Normal);
  if (triangles.empty())
    surfaceSolidBuffer.destroy();
  else
    surfaceSolidBuffer.setIndices(&triangles[0].index[0],
                                  int(triangles.size() * 3));

  surfaceWireframeBuffer.setPrimitive(GL_LINES);
  surfaceWireframeBuffer.setAttribute(qtm::MeshBuffer::Position,
                                      toFloats(vertices), numVertices);
  if (edges.empty())
    surfaceWireframeBuffer.destroy();
  else
    surfaceWireframeBuffer.setIndices(&edges[0].index[0],
                                      int(edges.size() * 2));
}

void QGLTetraMesh::UpdateTetraBuffers() {
  tetraDirty = false;
  if (top == NULL || top->GetTetrahedra().empty()) {
    tetraSolidBuffer.destroy();
    tetraWireframeBuffer.destroy();
    return;
  }
  const std::vector<Vec3f> &vertices = top->GetVertices();
  const std::vector<Tetrahedron> &tetras = top->GetTetrahedra();
  const std::vector<Edge> &edges = top->GetEdges();

  tetraWireframeBuffer.setPrimitive(GL_LINES);
  tetraWireframeBuffer.setAttribute(qtm::MeshBuffer::Position,
                                    toFloats(vertices), int(vertices.size()));
  if (edges.empty())
    tetraWireframeBuffer.destroy();
  else
    tetraWireframeBuffer.setIndices(&edges[0].index[0], int(edges.size() * 2));

  // one instance per tetrahedron with its 4 corners as instance attributes
  const int numTetras = int(tetras.size());
  std::vector<Vec3f> corners(tetras.size());
  for (GLuint k = 0; k < 4; ++k) {
    for (int i = 0; i < numTetras; ++i)
      corners[i] = vertices[tetras[i].index[k]];
    tetraSolidBuffer.setAttribute(k, toFloats(corners), numTetras, 3, 1);
  }
  const std::vector<float> depths = ComputeTetraDepths(tetras);
  tetraSolidBuffer.setAttribute(4, depths.data(), numTetras, 1, 1);
  tetraSolidBuffer.setPrimitive(GL_TRIANGLES);
  tetraSolidBuffer.setVertexCount(12);
  tetraSolidBuffer.setInstanceCount(numTetras);
}

void QGLTetraMesh::UpdateBoundingVolumeBuffer() {
  boundingVolumeDirty = false;
  boundingVolumeBufferMode = bboxMode;
  if (bboxMode != 1 && bboxMode != 2) {
    boundingVolumeBuffer.destroy();
    return;
  }
  BoundingBox bb;
  BoundingCube c;
  if (surf) {
    bb = surf->GetBoundingBox();
    c = surf->GetBoundingCube();
  }
  if (top) {
    bb = top->GetBoundingBox();
    c = top->GetBoundingCube();
  }
  if (surfacePreviewing) {
    bb = previewBBox;
    const Vec3f d = bb.max - bb.min;
    c.size = std::max(d.x, std::max(d.y, d.z));
    c.center = bb.min + d * 0.5f;
  }
  if (bboxMode == 2) {  // larger bounding cube
    bb.min = Vec3f(c.center.x - c.size / 2, c.center.y - c.size / 2,
                   c.center.z - c.size / 2);
    bb.max = Vec3f(c.center.x + c.size / 2, c.center.y + c.size / 2,
                   c.center.z + c.size / 2);
  }
  qtm::MeshData lines;
  qtm::primitives::appendBoxLines(lines, toQVector(bb.min), toQVector(bb.max));
  boundingVolumeBuffer.upload(lines, GL_LINES);
}

void QGLTetraMesh::UpdateOctreeBuffer() {
  octreeDirty = false;
  octreeBufferMode = octreeMode;
  if (oct == NULL || (octreeMode != 1 && octreeMode != 2)) {
    octreeBuffer.destroy();
    return;
  }
  // mode 2 shows the smallest leafs only
  const std::vector<OctreeNode *> &leafs =
      oct->getRootNode()->getLeafs(octreeMode == 2);
  qtm::MeshData lines;
  lines.positions.reserve(leafs.size() * 24);
  for (OctreeNode *on : leafs) {
    qtm::primitives::appendBoxLines(lines, toQVector(on->getMinBC()),
                                    toQVector(on->getMaxBC()));
  }
  octreeBuffer.upload(lines, GL_LINES);
}

void QGLTetraMesh::UpdateBuffers() {
  if (surfaceDirty) UpdateSurfaceBuffers();
  if (tetraDirty) UpdateTetraBuffers();
  if (boundingVolumeDirty || boundingVolumeBufferMode != bboxMode)
    UpdateBoundingVolumeBuffer();
  if (octreeDirty || octreeBufferMode != octreeMode) UpdateOctreeBuffer();
}

void QGLTetraMesh::DrawTetraSolid(const qtm::RenderContext &context_) {
  if (!tetraProgram || tetraSolidBuffer.isEmpty()) return;
  /// draw tetra when its centroid is between the front and back cutplanes
  const BoundingBox b = top->GetBoundingBox();
  const Vec3f dist = b.max - b.min;
  const QVector3D cutMin(b.max.x - dist.x * xUpperThreshold,
                         b.max.y - dist.y * yUpperThreshold,
                         b.max.z - dist.z * zUpperThreshold);
  const QVector3D cutMax(b.max.x - dist.x * xLowerThreshold,
                         b.max.y - dist.y * yLowerThreshold,
                         b.max.z - dist.z * zLowerThreshold);
  tetraProgram->bind();
  context_.setMatrixUniforms(*tetraProgram);
  tetraProgram->setUniformValue("u_cutMin", cutMin);
  tetraProgram->setUniformValue("u_cutMax", cutMax);
  tetraProgram->setUniformValue("u_shrink", 0.95f);
  tetraProgram->setUniformValue("u_color", toQVector(tetraColorSolid));
  tetraProgram->setUniformValue("u_outerColor", toQVector(tetraColorOuter));
  tetraProgram->setUniformValue("u_innerColor", toQVector(tetraColorInner));
  tetraProgram->setUniformValue("u_depthColoring", GLint(tetraDepthColoring));
  tetraSolidBuffer.draw();
  tetraProgram->release();
}

void QGLTetraMesh::Draw(const qtm::RenderContext &context_) {
  if (!isReady) return;
  UpdateBuffers();
  QOpenGLExtraFunctions *gl = context_.gl();
  // push solid faces back a little so wireframes on top stay visible
  gl->glPolygonOffset(1.0f, 1.0f);

  /// draw tetra mesh
  if (top != NULL) {
    if (drawTetraWireframe)
      context_.drawLines(tetraWireframeBuffer, toQColor(tetraColorWireframe));
    if (drawTetraSolid) {
      gl->glEnable(GL_CULL_FACE);
      gl->glEnable(GL_POLYGON_OFFSET_FILL);
      DrawTetraSolid(context_);
    }
  }
  /// draw surface if possible
  const QMatrix4x4 surfaceModel =
      surfacePreviewing ? previewModel : QMatrix4x4();
  switch (surfaceMode) {
    case 1:  // wireframe
      context_.drawLines(surfaceWireframeBuffer,
                         toQColor(surfaceColorWireframe), surfaceModel);
      break;
    case 0:  // surface with normals
      gl->glEnable(GL_CULL_FACE);
      gl->glEnable(GL_POLYGON_OFFSET_FILL);
      context_.drawSolid(surfaceSolidBuffer, ToQColor(surfaceColorSolid),
                         surfaceModel);
      break;
    default:  // 2 = hidden
      break;
  }
  gl->glDisable(GL_CULL_FACE);
  gl->glDisable(GL_POLYGON_OFFSET_FILL);

  /// draw bounding volume and octree
  context_.drawLines(boundingVolumeBuffer, QColor::fromRgbF(0.1f, 0.8f, 0.1f));
  context_.drawLines(octreeBuffer, QColor::fromRgbF(0.8f, 0.8f, 0.1f));
}

std::unique_ptr<TetraTools::TetrahedronTopology>
QGLTetraMesh::BuildTetraTopology(const std::vector<Vec3f> &verts_,
                                 const std::vector<Tetrahedron> &tetras_) {
  if (verts_.empty() || tetras_.empty() ||
      !TetraIndicesValid(verts_, tetras_)) {
    std::cerr << "Error! The tetrahedral mesh is empty or invalid."
              << std::endl;
    return nullptr;
  }
  std::unique_ptr<TetraTools::TetrahedronTopology> t(
      new TetraTools::TetrahedronTopology());
  // complete = false: the per-vertex maps, tetra edges etc. are not used by
  // the viewer; they are generated on first access if ever needed
  if (HasNegativeOrientation(verts_, tetras_)) {
    std::vector<Tetrahedron> flipped = tetras_;
    FlipOrientation(flipped);
    t->Init(verts_, flipped, false);
  } else {
    t->Init(verts_, tetras_, false);
  }
  return t;
}

void QGLTetraMesh::SetTetraTopology(
    std::unique_ptr<TetraTools::TetrahedronTopology> top_) {
  isReady = false;
  delete top;
  top = top_.release();
  MarkGeometryDirty();
  isReady = (top != NULL || surf != NULL);
}

bool QGLTetraMesh::UpdateTetraMesh(std::vector<Vec3f> &verts_,
                                   std::vector<Tetrahedron> &tetras_) {
  // keeps showing the surface if there is no usable tetra mesh
  std::unique_ptr<TetraTools::TetrahedronTopology> t =
      BuildTetraTopology(verts_, tetras_);
  const bool valid = (t != nullptr);
  SetTetraTopology(std::move(t));
  return valid;
}

void QGLTetraMesh::SetOctree(Octree *oct_) {
  delete oct;
  oct = oct_;
  octreeDirty = true;
}

void QGLTetraMesh::ClearSurface() {
  isReady = false;
  delete oct;
  oct = NULL;
  delete surf;
  surf = NULL;
  surfaceTransform.Clear();
  surfacePreviewing = false;
  committedModel.setToIdentity();
  MarkGeometryDirty();
  isReady = (top != NULL);
}

// The Load*() functions first load into temporary objects and replace the
// current mesh only on success, so a failed load keeps the current mesh.

void QGLTetraMesh::SetLoadedTetraMesh(
    std::unique_ptr<TetraTools::TetrahedronTopology> top_,
    std::unique_ptr<TetraTools::TriangleTopology> surf_) {
  isReady = false;
  ClearAll();
  top = top_.release();
  surf = surf_.release();
  isReady = (top != NULL || surf != NULL);
}

bool QGLTetraMesh::LoadSurface(const std::string &fileName_, bool repair_) {
  Timer t;
  t.start();
  TetraTools::TriMeshLoader gloader;
  if (!gloader.loadFile(fileName_, repair_)) {
    std::cerr << "Error loading file '" << fileName_ << "'." << std::endl;
    return false;
  }
  std::unique_ptr<TetraTools::TriangleTopology> newSurf(
      new TetraTools::TriangleTopology());
  newSurf->Init(gloader.GetVertices(), gloader.GetTriangles(), true);
  newSurf->GenerateNormals();
  const MeshRepairReport &repair = gloader.GetRepairReport();
  std::string summary = repair.Summary();
  if (repair.numBoundaryEdges || repair.numNonManifoldEdges) {
    if (!summary.empty()) summary += "; ";
    summary += "still " + std::to_string(repair.numBoundaryEdges) +
               " open and " + std::to_string(repair.numNonManifoldEdges) +
               " non-manifold edges";
  }
  isReady = false;
  ClearAll();
  surfaceRepairSummary = summary;
  surfaceRepaired = repair.Changed();
  surf = newSurf.release();
  isReady = true;
  t.stop();
  std::cout << "Finished loading SurfaceMesh in "
            << t.getElapsedTimeInMilliSec() << " ms." << std::endl;
  return true;
}

bool QGLTetraMesh::LoadTetgen(const std::string &fileName_) {
  Timer t;
  t.start();
  TetgenWrapper tloader;
  if (!tloader.loadAsTetgen(std::string(), fileName_)) {
    std::cerr << "Error loading Tetgen file '" << fileName_ << "'." << std::endl;
    return false;
  }
  if (!TetraIndicesValid(tloader.GetTetraVertices(), tloader.GetTetras())) {
    std::cerr << "Error! The Tetgen files contain invalid vertex indices."
              << std::endl;
    return false;
  }
  std::unique_ptr<TetraTools::TetrahedronTopology> newTop(
      new TetraTools::TetrahedronTopology());
  newTop->Init(tloader.GetTetraVertices(), tloader.GetTetras(), false);
  if (HasNegativeOrientation(newTop->GetVertices(), newTop->GetTetrahedra())) {
    std::vector<Tetrahedron> flipped = newTop->GetTetrahedra();
    FlipOrientation(flipped);
    newTop->Init(tloader.GetTetraVertices(), flipped, false);
  }
  std::unique_ptr<TetraTools::TriangleTopology> newSurf(
      new TetraTools::TriangleTopology());
  newSurf->Init(newTop->GetVertices(), newTop->GetSurfaceTriangles(), true);
  newSurf->GenerateNormals();
  isReady = false;
  ClearAll();
  top = newTop.release();
  surf = newSurf.release();
  isReady = true;
  t.stop();
  std::cout << "Finished loading Tetgen TetraMesh in "
            << t.getElapsedTimeInMilliSec() << " ms." << std::endl;
  return true;
}

bool QGLTetraMesh::SaveGMSH(const std::string &fileName_,
                            double mshVersion_) {
  if (top == NULL) return false;
  Timer t;
  t.start();
  GMSHWrapper gwriter;
  bool success = gwriter.saveAsGMSH(fileName_, top->GetTetrahedra(),
                                    top->GetVertices(), mshVersion_);
  t.stop();
  std::cout << "Finished saving GMSH in " << t.getElapsedTimeInMilliSec()
            << " ms." << std::endl;
  return success;
}

bool QGLTetraMesh::SaveTetgen(const std::string &fileName_) {
  if (top == NULL) return false;
  Timer t;
  t.start();
  TetgenWrapper twriter;
  // fileName_ is the extension-less prefix; saveAsTetgen() will append the
  // required ".node"/".ele" extensions using Tetgen's own file writers.
  bool success = twriter.saveAsTetgen(std::string(), fileName_,
                                      top->GetTetrahedra(), top->GetVertices());
  t.stop();
  std::cout << "Finished saving Tetgen in " << t.getElapsedTimeInMilliSec()
            << " ms." << std::endl;
  return success;
}

bool QGLTetraMesh::SaveSurface(const std::string &fileName_,
                               const std::string extension_) {
  if (surf == NULL) return false;
  Timer t;
  t.start();
  TetraTools::TriMeshWriter twriter;
  bool success = twriter.writeFile(fileName_, extension_, surf->GetVertices(),
                                   surf->GetTriangles());
  t.stop();
  std::cout << "Finished saving Surface in " << t.getElapsedTimeInMilliSec()
            << " ms." << std::endl;
  return success;
}

void QGLTetraMesh::BeginSurfaceTransform() {
  surfacePreviewing = false;
  committedModel.setToIdentity();
  if (surf == NULL) {
    surfaceTransform.Clear();
    return;
  }
  surfaceTransform.SetOriginal(surf->GetVertices(), surf->GetNormals());
}

QMatrix4x4 QGLTetraMesh::TransformMatrix() const {
  const Vec3f p = surfaceTransform.GetPivot();
  const Vec3f r = surfaceTransform.GetRotation();
  QMatrix4x4 m;
  m.translate(p.x, p.y, p.z);
  m.rotate(r.z, 0.0f, 0.0f, 1.0f);
  m.rotate(r.y, 0.0f, 1.0f, 0.0f);
  m.rotate(r.x, 1.0f, 0.0f, 0.0f);
  m.scale(surfaceTransform.GetScale());
  m.translate(-p.x, -p.y, -p.z);
  return m;
}

void QGLTetraMesh::DropDerivedMeshes() {
  delete oct;
  oct = NULL;
  if (top != NULL) {
    delete top;
    top = NULL;
    tetraDirty = true;
  }
  octreeDirty = true;
}

bool QGLTetraMesh::PreviewSurfaceTransform(float scale_, float xDeg_,
                                           float yDeg_, float zDeg_) {
  if (surf == NULL || !surfaceTransform.HasOriginal()) return false;
  surfaceTransform.SetScale(scale_);
  surfaceTransform.SetRotation(xDeg_, yDeg_, zDeg_);
  // the surface data still holds the committed transform
  previewModel = TransformMatrix() * committedModel.inverted();
  previewBBox = surfaceTransform.ComputeBoundingBox();
  surfacePreviewing = true;
  DropDerivedMeshes();
  boundingVolumeDirty = true;
  return true;
}

bool QGLTetraMesh::SetSurfaceTransform(float scale_, float xDeg_, float yDeg_,
                                       float zDeg_) {
  if (surf == NULL || !surfaceTransform.HasOriginal()) return false;
  isReady = false;
  surfaceTransform.SetScale(scale_);
  surfaceTransform.SetRotation(xDeg_, yDeg_, zDeg_);
  surfaceTransform.Apply(surf->GetVertices());
  surf->GenerateBoundingBox(false);
  if (surfaceTransform.HasOriginalNormals()) {
    std::vector<Vec3f> normals;
    surfaceTransform.ApplyToNormals(normals);
    surf->SetNormals(std::move(normals));
  } else {
    surf->GenerateNormals();
  }
  committedModel = TransformMatrix();
  surfacePreviewing = false;
  DropDerivedMeshes();
  surfaceDirty = true;
  boundingVolumeDirty = true;
  isReady = true;
  return true;
}

bool QGLTetraMesh::ReplaceSurface(const std::vector<Vec3f> &verts_,
                                  const std::vector<Triangle> &tris_) {
  if (surf == NULL || !surfaceTransform.HasOriginal() || verts_.empty() ||
      tris_.empty())
    return false;
  std::unique_ptr<TetraTools::TriangleTopology> newSurf(
      new TetraTools::TriangleTopology());
  newSurf->Init(verts_, tris_, true);
  newSurf->GenerateNormals();
  const float scale = surfaceTransform.GetScale();
  const Vec3f rotation = surfaceTransform.GetRotation();
  isReady = false;
  delete surf;
  surf = newSurf.release();
  BeginSurfaceTransform();
  // also drops the tetra mesh and the octree
  return SetSurfaceTransform(scale, rotation.x, rotation.y, rotation.z);
}

void QGLTetraMesh::generateOctree(const unsigned int depth_) {
  if (oct != NULL) {
    delete oct;
    oct = NULL;
  }
  if (surf == NULL) {
    std::cerr << "Error on Octree generation: Surface is empty..." << std::endl;
    return;
  }
  Timer t;
  t.start();
  oct = new Octree(depth_, &(surf->GetVertices()), &(surf->GetTriangles()));
  octreeDirty = true;
  t.stop();
  std::cout << "Octree Level " << oct->getDepth() << " generated in "
            << t.getElapsedTimeInMilliSec() << " ms." << std::endl;
}

void QGLTetraMesh::SetXRange(int lower, int upper) {
  xLowerThreshold = (float)lower / 100.0f;
  xUpperThreshold = (float)upper / 100.0f;
}

void QGLTetraMesh::SetYRange(int lower, int upper) {
  yLowerThreshold = (float)lower / 100.0f;
  yUpperThreshold = (float)upper / 100.0f;
}

void QGLTetraMesh::SetZRange(int lower, int upper) {
  zLowerThreshold = (float)lower / 100.0f;
  zUpperThreshold = (float)upper / 100.0f;
}

void QGLTetraMesh::translateSurfaceMesh(const Vec3f offset_) {
  if (surf == NULL) return;
  for (auto &it : surf->GetVertices()) {
    it += offset_;
  }
  // keep the bounding box in sync with the moved vertices
  surf->GenerateBoundingBox();
  MarkGeometryDirty();
}
