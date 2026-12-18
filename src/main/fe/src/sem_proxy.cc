//************************************************************************
//   proxy application v.0.0.1
//
//  semproxy.cpp: the main interface of  proxy application
//
//************************************************************************

#include "sem_proxy.h"
#include "insitu_gpu.h"
#include "field_codec.h"
#include "field_codec_gpu.h"
#include "ppm_image.h"

#include <cartesian_struct_builder.h>
#include <cartesian_unstruct_builder.h>
#include <sem_solver_acoustic.h>
#include <source_and_receiver_utils.h>

#include <algorithm>
#include <cxxopts.hpp>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <variant>

#include <filesystem>
#include <fstream>

#include <fcntl.h>   // open (pour fsync)
#include <sys/resource.h>
#include <unistd.h>  // fsync, close

using namespace SourceAndReceiverUtils;

namespace
{
// Debut du programme, pris a l'initialisation statique (avant main) avec une
// horloge monotone : sert au temps total ecrit dans metrics.csv.
const auto kProgramStart = std::chrono::steady_clock::now();

// Indice de maille contenant la coordonnee c (domaine [0, L], n mailles).
// Un point sur la face maximale (c == L) donnerait n : on le ramene dans
// [0, n-1] pour ne pas sortir du maillage.
int cellIndex(float c, int n, float L)
{
  const int i = static_cast<int>(std::floor((c * n) / L));
  return std::min(std::max(i, 0), n - 1);
}
}  // namespace

SEMproxy::SEMproxy(const SemProxyOptions& opt)
{
  const int order = opt.order;
  nb_elements_[0] = opt.ex;
  nb_elements_[1] = opt.ey;
  nb_elements_[2] = opt.ez;
  nb_nodes_[0] = opt.ex * order + 1;
  nb_nodes_[1] = opt.ey * order + 1;
  nb_nodes_[2] = opt.ez * order + 1;

  const float spongex = opt.boundaries_size;
  const float spongey = opt.boundaries_size;
  const float spongez = opt.boundaries_size;
  const std::array<float, 3> sponge_size = {spongex, spongey, spongez};
  src_coord_[0] = opt.srcx;
  src_coord_[1] = opt.srcy;
  src_coord_[2] = opt.srcz;

  domain_size_[0] = opt.lx;
  domain_size_[1] = opt.ly;
  domain_size_[2] = opt.lz;

  if (opt.no_seismos && opt.insitu_sismos)
    throw std::runtime_error("--no-seismos et --insitu-sismos sont incompatibles");
  if (opt.no_seismos && opt.trigger_threshold > 0)
    throw std::runtime_error("--no-seismos et --trigger-threshold sont incompatibles");
  if (opt.trigger_threshold > 0)
    std::filesystem::create_directories(opt.trigger_folder);
  if (opt.no_seismos && opt.stop_after_receivers > 0)
    throw std::runtime_error("--no-seismos et --stop-after-receivers sont incompatibles");

  seismo_dir_ = opt.seismo_dir;
  readReceivers(opt.receivers_file, opt);
  // Comportement par defaut annonce explicitement : les sismogrammes sont ecrits
  // (petit fichier CSV) sauf avec --no-seismos ; le fsync seulement avec --fsync.
  if (!opt.no_seismos)
    std::cout << "Seismograms will be written to " << seismo_dir_
              << "/ (default; --no-seismos to disable, --fsync to sync them)"
              << std::endl;

  bool isModelOnNodes = opt.isModelOnNodes;
  opt_ = opt;

  // snapshots
  is_snapshots_ = opt.snapshots;
  snap_time_interval_ = opt.snap_interval;
  snap_folder_ = opt.snap_folder;
  if (is_snapshots_) std::filesystem::create_directories(snap_folder_);


  // slices
  is_slices_ = opt.slices;
  slice_axis_ = opt.slice_axis;
  slice_pos_ = opt.slice_pos;
  slice_folder_ = opt.slice_folder;
  if (is_slices_) std::filesystem::create_directories(slice_folder_);
  is_slice_image_ = opt.slice_image;
  if (is_slice_image_) std::filesystem::create_directories(opt.image_folder);

  isElastic_ = opt.isElastic;
  cout << boolalpha;
  bool isElastic = isElastic_;

  const SolverFactory::methodType methodType = getMethod(opt.method);
  const SolverFactory::implemType implemType = getImplem(opt.implem);
  const SolverFactory::meshType meshType = getMesh(opt.mesh);
  const SolverFactory::modelLocationType modelLocation =
      isModelOnNodes ? SolverFactory::modelLocationType::OnNodes
                     : SolverFactory::modelLocationType::OnElements;
  const SolverFactory::physicType physicType =
      SolverFactory::physicType::Acoustic;

  float lx = domain_size_[0];
  float ly = domain_size_[1];
  float lz = domain_size_[2];
  int ex = nb_elements_[0];
  int ey = nb_elements_[1];
  int ez = nb_elements_[2];

  if (meshType == SolverFactory::Struct)
  {
    switch (order)
    {
      case 1: {
        model::CartesianStructBuilder<float, int, 1> builder(
            ex, lx, ey, ly, ez, lz, isModelOnNodes);
        m_mesh = builder.getModel();
        break;
      }
      case 2: {
        model::CartesianStructBuilder<float, int, 2> builder(
            ex, lx, ey, ly, ez, lz, isModelOnNodes);
        m_mesh = builder.getModel();
        break;
      }
      case 3: {
        model::CartesianStructBuilder<float, int, 3> builder(
            ex, lx, ey, ly, ez, lz, isModelOnNodes);
        m_mesh = builder.getModel();
        break;
      }
      default:
        throw std::runtime_error(
            "Order other than 1 2 3 is not supported (semproxy)");
    }
  }
  else if (meshType == SolverFactory::Unstruct)
  {
    model::CartesianParams<float, int> param(order, ex, ey, ez, lx, ly, lz,
                                             isModelOnNodes);
    model::CartesianUnstructBuilder<float, int> builder(param);
    m_mesh = builder.getModel();
  }
  else
  {
    throw std::runtime_error("Incorrect mesh type (SEMproxy ctor.)");
  }

  // time parameters
  if (opt.autodt)
  {
    float cfl_factor = (order == 2) ? 0.5 : 0.7;
    dt_ = find_cfl_dt(cfl_factor);
  }
  else
  {
    dt_ = opt.dt;
  }
  timemax_ = opt.timemax;
  num_sample_ = timemax_ / dt_;

  m_solver = SolverFactory::createSolver(methodType, implemType, meshType,
                                         modelLocation, physicType, order);
  m_solver->computeFEInit(*m_mesh, sponge_size, opt.surface_sponge,
                          opt.taper_delta);

  initFiniteElem();

  std::cout << "Number of node is " << m_mesh->getNumberOfNodes() << std::endl;
  std::cout << "Number of element is " << m_mesh->getNumberOfElements()
            << std::endl;
  std::cout << "Launching the Method " << opt.method << ", the implementation "
            << opt.implem << " and the mesh is " << opt.mesh << std::endl;
  std::cout << "Model is on " << (isModelOnNodes ? "nodes" : "elements")
            << std::endl;
  std::cout << "Physics type is " << (isElastic ? "elastic" : "acoustic")
            << std::endl;
  std::cout << "Order of approximation will be " << order << std::endl;
  std::cout << "Time step is " << dt_ << "s" << std::endl;
  std::cout << "Simulated time is " << timemax_ << "s" << std::endl;
}

static void syncFile(const std::string& path)
{
  const int fd = ::open(path.c_str(), O_RDONLY);
  if (fd >= 0)
  {
    ::fsync(fd);
    ::close(fd);
  }
}

void SEMproxy::run()
{
  // accumulateurs de durees (type garde pour l'ecriture de metrics.csv)
  time_point<system_clock> totalComputeTime, totalOutputTime;
  std::chrono::steady_clock::time_point startOutputTime;  // annexe 1
  double snapshotWriteTime = 0.0;  
  int snapshotCount = 0;           
  std::size_t snapshotBytes = 0;  

    std::vector<InsituRecord> insituRecords; 
  double insituTime = 0.0;
  double insituVelTime = 0.0;
  double insituHistTime = 0.0;
  std::vector<int> histSteps;
  std::vector<std::vector<std::size_t>> histRows;
  const std::size_t velNodes =
      opt_.insitu_vel ? static_cast<std::size_t>(m_mesh->getNumberOfNodes()) : 0;
  std::vector<double> velMax(velNodes, 0.0); 
  std::vector<int> velStep(velNodes, 0);

  // Mode "device" : histogramme et pics par noeud calcules sur le GPU, le champ
  // n'est pas lu par l'hote (seuls les resultats reduits sont rapatries).
  // Mode "host" (ou build sans Kokkos) : boucles sur l'hote, apres la sonde de copie.
#ifdef USE_KOKKOS
  const bool insituOnDevice = (opt_.insitu_mode == "device");
  // Espace memoire par defaut de l'espace d'execution. Verifie a l'execution
  // (nom affiche au lancement) : \"Cuda\", c'est-a-dire CudaSpace (memoire du GPU
  // seul), et non CudaUVMSpace, malgre Kokkos_ENABLE_CUDA_UVM=ON. Le gain sur l'histogramme (910 s -> 0,06 s en M, commit 7777beb)
  // vient de l'histogramme local par equipe (HistogramTeam) : deplacer seulement
  // ces tampons n'avait rien change.
  using InsituMem = Kokkos::DefaultExecutionSpace::memory_space;
  if (insituOnDevice)
    std::cout << "---- In-situ buffers memory space : " << InsituMem::name()
              << std::endl;
  Kokkos::View<double*, InsituMem> velMaxD("velMaxD", insituOnDevice ? velNodes : 0);
  Kokkos::View<int*, InsituMem> velStepD("velStepD", insituOnDevice ? velNodes : 0);
  Kokkos::View<unsigned long long*, InsituMem> histD(
      "histD", (insituOnDevice && opt_.insitu_hist) ? opt_.insitu_hist_bins + 2 : 0);
#else
  const bool insituOnDevice = false;
#endif

  // sismos in-situ : un accumulateur par recepteur (memoire constante)
  std::vector<SeismoStream> seismoStreams(opt_.insitu_sismos ? nb_receivers_ : 0);
  double insituSismosTime = 0.0;
  double seismoExtractTime = 0.0;  // extraction des recepteurs (dont migration UVM)                   

  // TP3 : declenchement. -1 = recepteur pas encore atteint par l'onde.
  const bool trigger = opt_.trigger_threshold > 0;
  std::vector<int> triggerStep(trigger ? nb_receivers_ : 0, -1);

  // TP3 : arret anticipe. On attend que l'onde ait atteint tous les recepteurs,
  // puis encore stopDelaySteps pas (le temps que l'onde passe), et on s'arrete.
  const bool stopOn = opt_.stop_after_receivers > 0;
  const int stopDelaySteps =
      static_cast<int>(std::lround(opt_.stop_after_receivers / dt_));
  std::vector<int> arrivalStep(stopOn ? nb_receivers_ : 0, -1);
  // Facteur de seuil par recepteur : 1 (seuil absolu), ou dref / d pour suivre la
  // decroissance de l'amplitude en 1/d (--threshold-dref).
  std::vector<double> thrScale(nb_receivers_, 1.0);
  if (opt_.threshold_dref > 0)
    for (int r = 0; r < nb_receivers_; r++)
    {
      double d2 = 0.0;
      for (int k = 0; k < 3; k++)
        d2 += (rcv_coords_[r][k] - src_coord_[k]) * (rcv_coords_[r][k] - src_coord_[k]);
      thrScale[r] = opt_.threshold_dref / std::max(std::sqrt(d2), 1.0);
    }
  int nbArrived = 0;
  int lastArrival = -1;  // pas ou le dernier recepteur a ete atteint
  planned_steps_ = num_sample_;

  double sliceWriteTime = 0.0;     // secondes passées à écrire les slices
  int sliceCount = 0;              // nombre de slices écrites
  std::size_t sliceBytes = 0;      // octets écrits au total (slices)
  double sliceExtractTime = 0.0;   // secondes passées à extraire les slices
  double sliceFsyncTime = 0.0;     // secondes passées dans fsync (slices)

  SEMsolverDataAcoustic solverData(i1, i2, myRHSTerm, pnGlobal, rhsElement,
                                   rhsWeights);

  for (int indexTimeSample = 0; indexTimeSample < num_sample_;
       indexTimeSample++)
  {
#ifdef USE_KOKKOS
    Kokkos::fence();  // annexe 1 : le GPU a fini le travail precedent
#endif
    const auto startCompute = std::chrono::steady_clock::now();
    m_solver->computeOneStep(dt_, indexTimeSample, solverData);
#ifdef USE_KOKKOS
    Kokkos::fence();  // annexe 1 : attendre la vraie fin du calcul GPU
#endif
    totalComputeTime += std::chrono::duration_cast<system_clock::duration>(
        std::chrono::steady_clock::now() - startCompute);
    startOutputTime = std::chrono::steady_clock::now();
  
    if (!opt_.quiet && indexTimeSample % 50 == 0)
    {
      m_solver->outputSolutionValues(indexTimeSample, i1, rhsElement[0],
                                     pnGlobal, "pnGlobal");
    }

    // Save pressure at receivers
    if (!opt_.no_seismos)  // --no-seismos : pas de lecture sur l'hote (UVM)
    {
      // Extraction des recepteurs : lecture de quelques noeuds du champ depuis
      // l'hote. Avec la memoire unifiee (UVM), cette lecture fait migrer des
      // pages GPU -> hote (annexe, section 2) : on la chronometre a part. Le GPU
      // est deja synchronise par le fence qui suit computeOneStep. Le retour des
      // pages vers le GPU apparait dans le temps de calcul du pas suivant.
      const auto startExtract = std::chrono::steady_clock::now();
      const int order = m_mesh->getOrder();
      const int npe = order + 1;

      for (int r = 0; r < nb_receivers_; r++)
      {
        float val = 0.f;
        for (int i = 0; i < npe; i++)
          for (int j = 0; j < npe; j++)
            for (int k = 0; k < npe; k++)
            {
              int nodeIdx = m_mesh->globalNodeIndex(rhsElementRcv[r], i, j, k);
              int local = i + j * npe + k * npe * npe;
              val += solverData.m_pnGlobal(nodeIdx, i1) * rhsWeightsRcv(r, local);
            }
        pnAtReceiver(r, indexTimeSample) = val;
      }
      seismoExtractTime += std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - startExtract)
                               .count();
    }

    // TP3 : declenchement sur evenement. Un recepteur est "atteint" au premier
    // pas ou |p| depasse le seuil absolu ; on ecrit alors un snapshot (un seul
    // si plusieurs recepteurs sont atteints au meme pas). Le test ne lit que
    // pnAtReceiver, deja sur l'hote : il ne coute presque rien.
    if (trigger)
    {
      const auto startCheck = std::chrono::steady_clock::now();
      bool declenche = false;
      for (int r = 0; r < nb_receivers_; r++)
        if (triggerStep[r] < 0 &&
            std::fabs(pnAtReceiver(r, indexTimeSample)) >
                opt_.trigger_threshold * thrScale[r])
        {
          triggerStep[r] = indexTimeSample;
          declenche = true;
        }
      trigger_check_s_ += std::chrono::duration<double>(
                              std::chrono::steady_clock::now() - startCheck)
                              .count();
      if (declenche)
      {
        const auto startWrite = std::chrono::steady_clock::now();
        trigger_bytes_ += saveSnapshot(indexTimeSample, solverData.m_pnGlobal,
                                       opt_.trigger_folder, trigger_sync_s_,
                                       trigger_copy_s_);
        trigger_write_s_ += std::chrono::duration<double>(
                                std::chrono::steady_clock::now() - startWrite)
                                .count();
        trigger_count_++;
      }
    }

    // Sismos in-situ : on ajoute la valeur de ce pas a chaque accumulateur.
    // Pas besoin d'un autre fence : on ne lit que pnAtReceiver, deja sur l'hote.
    if (opt_.insitu_sismos)
    {
      const auto startSismos = std::chrono::steady_clock::now();
      const double t = indexTimeSample * dt_;  // meme calcul que saveSeismos
      for (int r = 0; r < nb_receivers_; r++)
        seismoStreams[r].add(pnAtReceiver(r, indexTimeSample), t);
      insituSismosTime += std::chrono::duration<double>(
                              std::chrono::steady_clock::now() - startSismos)
                              .count();
    }

  if (is_snapshots_ && indexTimeSample % snap_time_interval_ == 0)
  {
      auto startSnap = std::chrono::steady_clock::now();

      snapshotBytes += saveSnapshot(
          indexTimeSample, solverData.m_pnGlobal);

      snapshotWriteTime += std::chrono::duration<double>(
          std::chrono::steady_clock::now() - startSnap
      ).count();

      snapshotCount++;
  }
  
    // Sonde (sujet) : temps de la copie GPU -> hote, isole du calcul. Avec la
    // memoire partagee, les pages migrent a la 1re lecture du champ par le CPU :
    // on fait cette 1re lecture ici, avant toutes les analyses sur l'hote
    // (pics, histogramme, stats), et on la chronometre seule.
    const bool insituStep =
        (opt_.insitu_stats || opt_.insitu_hist || opt_.insitu_vel) &&
        indexTimeSample % opt_.insitu_interval == 0;
    if (insituStep && !insituOnDevice && opt_.insitu_mode == "host")
    {
#ifdef USE_KOKKOS
      Kokkos::fence();
#endif
      const auto startCopy = std::chrono::steady_clock::now();
      double touch = 0.0;
      for (int n = 0; n < m_mesh->getNumberOfNodes(); n++)
        touch += solverData.m_pnGlobal(n, i1);
      touchSink_ += touch;
      insitu_copy_s_ += std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - startCopy)
                            .count();
    }

    const auto tVel0 = std::chrono::steady_clock::now();
    if (opt_.insitu_vel && indexTimeSample % opt_.insitu_interval == 0)
    {
#ifdef USE_KOKKOS
      Kokkos::fence();
      if (insituOnDevice)
      {
        Kokkos::parallel_for(
            "insitu_vel", static_cast<int>(velNodes),
            PeakPerNode<arrayReal, decltype(velMaxD), decltype(velStepD)>{
                solverData.m_pnGlobal, i1, velMaxD, velStepD, indexTimeSample});
        Kokkos::fence();  // annexe 1 : fin reelle du calcul avant le chrono
      }
      else
#endif
      for (std::size_t n = 0; n < velNodes; ++n)
      {
        double v = solverData.m_pnGlobal(static_cast<int>(n), i1);
        if (v < 0.0) v = -v;
        if (v > velMax[n])
        {
          velMax[n] = v;
          velStep[n] = indexTimeSample;
        }
      }
    }

    insituVelTime += std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - tVel0)
                         .count();
    const auto tHist0 = std::chrono::steady_clock::now();

    if (opt_.insitu_hist && indexTimeSample % opt_.insitu_interval == 0)
    {
      StreamHistogram h;
      h.init(opt_.insitu_hist_bound, opt_.insitu_hist_bins);
#ifdef USE_KOKKOS
      Kokkos::fence();
      if (insituOnDevice)
      {
        Kokkos::deep_copy(histD, 0ULL);
        using HistFunctor = HistogramTeam<arrayReal, decltype(histD)>;
        const int nnodes = m_mesh->getNumberOfNodes();
        const int chunk = 8192;  // noeuds par equipe
        const int nk = opt_.insitu_hist_bins + 2;
        Kokkos::TeamPolicy<> policy((nnodes + chunk - 1) / chunk, Kokkos::AUTO);
        Kokkos::parallel_for(
            "insitu_hist",
            policy.set_scratch_size(
                0, Kokkos::PerTeam(HistFunctor::scratch_view::shmem_size(nk))),
            HistFunctor{solverData.m_pnGlobal, i1, opt_.insitu_hist_bound,
                        opt_.insitu_hist_bins, nnodes, chunk, histD});
        Kokkos::fence();
        // seules les nbins + 2 classes reviennent sur l'hote
        auto histH = Kokkos::create_mirror_view_and_copy(Kokkos::HostSpace(), histD);
        for (int k = 0; k < opt_.insitu_hist_bins + 2; ++k) h.counts[k] = histH(k);
      }
      else
#endif
      for (int n = 0; n < m_mesh->getNumberOfNodes(); ++n)
      {
        h.add(solverData.m_pnGlobal(n, i1));
      }
      histSteps.push_back(indexTimeSample);
      histRows.push_back(h.counts);
    }

    insituHistTime += std::chrono::duration<double>(
                          std::chrono::steady_clock::now() - tHist0)
                          .count();

    if (opt_.insitu_stats && indexTimeSample % opt_.insitu_interval == 0)
    {
      const auto startInsitu = std::chrono::steady_clock::now();
      const RunningStats s =
          (opt_.insitu_mode == "host") ? computeStatsHost(solverData.m_pnGlobal)
                                       : computeStatsDevice(solverData.m_pnGlobal);
#ifdef USE_KOKKOS
      Kokkos::fence();  // annexe 1 : fin reelle de l'analyse avant d'arreter le chrono
#endif
      const double sec = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - startInsitu)
                             .count();
      insituTime += sec;
      insituRecords.push_back(
          {indexTimeSample, static_cast<double>(indexTimeSample) * dt_, s, sec});
    }
  
    // Slice du champ d'onde (mêmes pas de temps que les snapshots)
    if (is_slices_ && indexTimeSample % snap_time_interval_ == 0)
    {
      sliceBytes += saveSlice(indexTimeSample, solverData.m_pnGlobal,
                              sliceExtractTime, sliceWriteTime, sliceFsyncTime);
      sliceCount++;
    }


    // Image PPM de la slice (TP3, partie 1), memes pas que les slices
    if (is_slice_image_ && indexTimeSample % snap_time_interval_ == 0)
      image_bytes_ += saveSliceImage(indexTimeSample, solverData.m_pnGlobal);

    swap(i1, i2);

    auto tmp = solverData.m_i1;
    solverData.m_i1 = solverData.m_i2;
    solverData.m_i2 = tmp;

#ifdef USE_KOKKOS
    Kokkos::fence();  // annexe 1 : les traitements in-situ sur GPU sont finis
#endif
    totalOutputTime += std::chrono::duration_cast<system_clock::duration>(
        std::chrono::steady_clock::now() - startOutputTime);

    // TP3 : arret anticipe. Le test ne lit que pnAtReceiver (deja sur l'hote) ;
    // il est fait a la fin du pas, quand toutes les sorties du pas sont ecrites.
    if (stopOn)
    {
      const auto startStop = std::chrono::steady_clock::now();
      for (int r = 0; r < nb_receivers_; r++)
        if (arrivalStep[r] < 0 &&
            std::fabs(pnAtReceiver(r, indexTimeSample)) >
                opt_.stop_threshold * thrScale[r])
        {
          arrivalStep[r] = indexTimeSample;
          if (++nbArrived == nb_receivers_) lastArrival = indexTimeSample;
        }
      const bool arret = lastArrival >= 0 &&
                         indexTimeSample >= lastArrival + stopDelaySteps &&
                         indexTimeSample + 1 < num_sample_;
      stop_check_s_ += std::chrono::duration<double>(
                           std::chrono::steady_clock::now() - startStop)
                           .count();
      if (arret)
      {
        stop_step_ = indexTimeSample;
        stop_reason_ = "receivers";
        break;
      }
    }
  }

  // Arret anticipe : la suite (sismos, analyses de fin, metriques) ne porte que
  // sur les pas vraiment calcules.
  if (stop_step_ >= 0)
  {
    num_sample_ = stop_step_ + 1;
    std::cout << "---- Early stop         : step " << stop_step_ << " (t = "
              << stop_step_ * dt_ << " s) instead of " << planned_steps_
              << " steps, last receiver reached at step " << lastArrival
              << ", " << 100.0 * (planned_steps_ - num_sample_) / planned_steps_
              << " % of the steps saved." << std::endl;
  }
  else if (stopOn)
  {
    std::cout << "---- Early stop         : not triggered (" << nbArrived << "/"
              << nb_receivers_ << " receivers reached)." << std::endl;
  }
  
  const auto tWrite0 = std::chrono::steady_clock::now();
#ifdef USE_KOKKOS
  if (opt_.insitu_vel && insituOnDevice)
  {
    Kokkos::fence();
    auto maxH = Kokkos::create_mirror_view_and_copy(Kokkos::HostSpace(), velMaxD);
    auto stepH = Kokkos::create_mirror_view_and_copy(Kokkos::HostSpace(), velStepD);
    for (std::size_t n = 0; n < velNodes; ++n)
    {
      velMax[n] = maxH(n);
      velStep[n] = stepH(n);
    }
  }
#endif
  // Vitesse du front, regression faite ici sur les pics deja en memoire (meme
  // methode que analysis/vitesse_insitu.py) : on n'a plus besoin d'ecrire puis
  // de relire le fichier des pics (2 Go en L).
  double velFitTime = 0.0;
  if (opt_.insitu_vel && velNodes > 0)
  {
    const auto tFit0 = std::chrono::steady_clock::now();
    const int interval = opt_.insitu_interval;
    const int lastAnalyzed = ((num_sample_ - 1) / interval) * interval;
    const int nbAnalyses = lastAnalyzed / interval + 1;
    // source supposee au centre de la boite des noeuds (comme le script Python)
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (std::size_t n = 0; n < velNodes; ++n)
      for (int k = 0; k < 3; ++k)
      {
        const double c = m_mesh->nodeCoord(static_cast<int>(n), k);
        lo[k] = std::min(lo[k], c);
        hi[k] = std::max(hi[k], c);
      }
    const double src[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2,
                           (lo[2] + hi[2]) / 2};
    std::vector<float> rNode(velNodes);
    double rMaxAll = 0.0;
    for (std::size_t n = 0; n < velNodes; ++n)
    {
      double d2 = 0.0;
      for (int k = 0; k < 3; ++k)
      {
        const double d = m_mesh->nodeCoord(static_cast<int>(n), k) - src[k];
        d2 += d * d;
      }
      rNode[n] = static_cast<float>(std::sqrt(d2));
      rMaxAll = std::max(rMaxAll, static_cast<double>(rNode[n]));
    }
    // 1) couches de 50 m : la premiere ou plus de 10 % des noeuds ont leur pic a
    //    la derniere analyse marque la limite atteinte par l'onde
    const int nb50 = static_cast<int>(rMaxAll / 50.0) + 1;
    std::vector<std::size_t> cnt50(nb50, 0), fin50(nb50, 0);
    for (std::size_t n = 0; n < velNodes; ++n)
    {
      const int c = std::min(static_cast<int>(rNode[n] / 50.0), nb50 - 1);
      ++cnt50[c];
      if (velStep[n] / interval == nbAnalyses - 1) ++fin50[c];
    }
    double rLim = rMaxAll;
    for (int c = 0; c < nb50; ++c)
      if (cnt50[c] > 0 && static_cast<double>(fin50[c]) / cnt50[c] > 0.10)
      {
        rLim = 50.0 * c;
        break;
      }
    const double rMin = 150.0;
    rLim = std::min(rLim, 600.0);  // au-dela, les reflexions sur les bords
    // 2) moyenne de r et de t_pic par couche de 25 m, puis t = t0 + r / v
    const int nb25 = rLim > rMin ? static_cast<int>(std::ceil((rLim - rMin) / 25.0)) : 0;
    std::vector<double> sr(nb25, 0.0), st(nb25, 0.0);
    std::vector<std::size_t> sn(nb25, 0);
    for (std::size_t n = 0; n < velNodes; ++n)
    {
      const double r = rNode[n];
      const int ia = velStep[n] / interval;
      if (r < rMin || r >= rLim || ia <= 0 || ia >= nbAnalyses - 1) continue;
      const int c = static_cast<int>((r - rMin) / 25.0);
      if (c < 0 || c >= nb25) continue;
      sr[c] += r;
      st[c] += velStep[n] * dt_;
      ++sn[c];
    }
    double mx = 0, my = 0, sxx = 0, sxy = 0;
    int m = 0;
    for (int c = 0; c < nb25; ++c)
      if (sn[c] > 0)
      {
        mx += sr[c] / sn[c];
        my += st[c] / sn[c];
        ++m;
      }
    if (m >= 2)
    {
      mx /= m;
      my /= m;
      for (int c = 0; c < nb25; ++c)
        if (sn[c] > 0)
        {
          const double x = sr[c] / sn[c] - mx, y = st[c] / sn[c] - my;
          sxx += x * x;
          sxy += x * y;
        }
      vel_fit_m_s_ = sxy > 0 ? sxx / sxy : 0.0;
    }
    velFitTime =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - tFit0).count();
    vel_fit_s_ = velFitTime;
    std::cout << "---- In-situ front velocity : " << vel_fit_m_s_ << " m/s (" << m
              << " shells, r in [" << rMin << ", " << rLim << "[ m, fit "
              << velFitTime << " s)." << std::endl;
  }
  if (opt_.insitu_vel && !opt_.insitu_vel_nofile)
  {
    std::ofstream vf(opt_.insitu_vel_file);
    if (!vf) throw std::runtime_error("Cannot open " + opt_.insitu_vel_file);
    vf << "x,y,z,max_abs,step_pic,t_pic\n";
    for (std::size_t n = 0; n < velNodes; ++n)
    {
      const int ni = static_cast<int>(n);
      vf << m_mesh->nodeCoord(ni, 0) << "," << m_mesh->nodeCoord(ni, 1) << ","
         << m_mesh->nodeCoord(ni, 2) << "," << velMax[n] << "," << velStep[n]
         << "," << static_cast<double>(velStep[n]) * dt_ << "\n";
    }
    std::cout << "---- In-situ peaks written to " << opt_.insitu_vel_file << " ("
              << velNodes << " nodes)." << std::endl;
  }

  if (opt_.insitu_hist)
  {
    std::ofstream hf(opt_.insitu_hist_file);
    if (!hf) throw std::runtime_error("Cannot open " + opt_.insitu_hist_file);
    hf << "step,t,borne,nb_bins,sous,sur";
    for (int k = 0; k < opt_.insitu_hist_bins; ++k) hf << ",count_" << k;
    hf << "\n";
    for (std::size_t r = 0; r < histRows.size(); ++r)
    {
      const auto& c = histRows[r];
      hf << histSteps[r] << "," << static_cast<double>(histSteps[r]) * dt_
         << "," << opt_.insitu_hist_bound << "," << opt_.insitu_hist_bins
         << "," << c[0] << "," << c[opt_.insitu_hist_bins + 1];
      for (int k = 1; k <= opt_.insitu_hist_bins; ++k) hf << "," << c[k];
      hf << "\n";
    }
    std::cout << "---- In-situ histogram written to " << opt_.insitu_hist_file
              << " (" << histRows.size() << " histograms)." << std::endl;
  }

  if (opt_.insitu_stats)
  {
    writeInsituStats(insituRecords);
    std::cout << "---- In-situ analysis time : " << insituTime << " seconds ("
              << insituRecords.size() << " analyses, mode " << opt_.insitu_mode
              << ")." << std::endl;
    // Volume GPU -> hote par analyse (valeur calculee, pas mesuree) :
    //  - host   : tout le champ migre (une fois, quelle que soit l'analyse) ;
    //  - device : seulement les resultats reduits (stats + classes de
    //             l'histogramme) ; les pics par noeud reviennent une fois, a la fin.
    const std::size_t nbNodes = static_cast<std::size_t>(m_mesh->getNumberOfNodes());
    const std::size_t bytesPerAnalysis =
        insituOnDevice
            ? sizeof(RunningStats) +
                  (opt_.insitu_hist ? (opt_.insitu_hist_bins + 2) * sizeof(unsigned long long) : 0)
            : nbNodes * sizeof(float);
    std::cout << "---- Data moved to host    : " << bytesPerAnalysis
              << " bytes per analysis." << std::endl;
    if (insituOnDevice && opt_.insitu_vel)
      std::cout << "---- Peaks moved to host   : "
                << nbNodes * (sizeof(double) + sizeof(int))
                << " bytes, once at the end." << std::endl;
    }

  if (opt_.fsync_snapshots)
  {
    if (opt_.insitu_vel && !opt_.insitu_vel_nofile) syncFile(opt_.insitu_vel_file);
    if (opt_.insitu_hist) syncFile(opt_.insitu_hist_file);
    if (opt_.insitu_stats) syncFile(opt_.insitu_file);
  }
  // la regression est chronometree a part (vel_fit_s) : on la retire de l'ecriture
  insitu_write_s_ = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - tWrite0)
                        .count() -
                    velFitTime;
  insitu_stats_s_ = insituTime;
  insitu_hist_s_ = insituHistTime;
  insitu_vel_s_ = insituVelTime;

  if (opt_.insitu_sismos)
  {
    // Analyses de fin de simulation, sur le signal deja en memoire
    const auto startFinal = std::chrono::steady_clock::now();
    std::vector<double> t(num_sample_);
    for (int n = 0; n < num_sample_; n++) t[n] = n * dt_;  // meme calcul que saveSeismos

    std::vector<SeismoFinal> finals(nb_receivers_);
    std::vector<double> dist(nb_receivers_), tPeak(nb_receivers_),
        tFirst(nb_receivers_);
    for (int r = 0; r < nb_receivers_; r++)
    {
      std::vector<double> p(num_sample_);
      for (int n = 0; n < num_sample_; n++) p[n] = pnAtReceiver(r, n);
      finals[r] = analyseFinale(p, t, dt_, seismoStreams[r]);

      const double dx = rcv_coords_[r][0] - src_coord_[0];
      const double dy = rcv_coords_[r][1] - src_coord_[1];
      const double dz = rcv_coords_[r][2] - src_coord_[2];
      dist[r] = std::sqrt(dx * dx + dy * dy + dz * dz);
      tPeak[r] = seismoStreams[r].t_peak;
      tFirst[r] = finals[r].t_first;
    }
    // la regression a besoin d'au moins 2 recepteurs a des distances differentes
    std::array<double, 2> velPeak = {0, 0}, velFirst = {0, 0};
    if (nb_receivers_ >= 2)
    {
      velPeak = regressionVitesse(dist, tPeak);
      velFirst = regressionVitesse(dist, tFirst);
    }
    const double finalTime = std::chrono::duration<double>(
                                 std::chrono::steady_clock::now() - startFinal)
                                 .count();

    insitu_sismos_loop_s_ = insituSismosTime;  // pour metrics.csv
    insitu_sismos_final_s_ = finalTime;
    writeInsituSismos(seismoStreams, finals, velPeak, velFirst);
    std::cout << "---- In-situ seismo time  : " << insituSismosTime
              << " seconds in the loop + " << finalTime
              << " seconds at the end (" << nb_receivers_ << " receivers)."
              << std::endl;
  }

  // --no-seismos (mesure de reference) : ni ecriture ni fsync des sismos
  double seismoWriteTime = 0.0;
  std::size_t seismoBytes = 0;

  seismo_extract_s_ = seismoExtractTime;  // pour metrics.csv

  if (trigger)
  {
    writeTriggers(triggerStep);
    std::cout << "---- Triggered snapshots : " << trigger_count_ << " ("
              << trigger_bytes_ << " bytes, " << trigger_write_s_
              << " s write, " << trigger_check_s_ << " s check)." << std::endl;
  }

  if (!opt_.no_seismos)
  {
    std::cout << "---- Seismo extract time : " << seismoExtractTime
              << " seconds (all steps)." << std::endl;
    const auto startSeismo = std::chrono::steady_clock::now();
    saveSeismos();
    seismoWriteTime =
        std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                      startSeismo)
            .count();
    seismoBytes = std::filesystem::file_size(seismo_dir_ + "/seismos.csv");
    std::cout << "---- Seismo write time   : " << seismoWriteTime
              << " seconds." << std::endl;

    // Persistance (annexe, section 3) : l'ecriture ci-dessus s'arrete quand les
    // donnees sont dans le cache du systeme ; fsync attend qu'elles soient sur
    // le disque. On chronometre fsync a part : persistance = ecriture + fsync.
    // Seulement avec --fsync : un run sans option ne force pas l'ecriture disque.
    if (opt_.fsync_snapshots)
    {
      const auto startSync = std::chrono::steady_clock::now();
      for (const char* nom : {"/seismos.csv", "/receivers.csv"})
      {
        const int fd = ::open((seismo_dir_ + nom).c_str(), O_RDONLY);
        if (fd >= 0)
        {
          ::fsync(fd);
          ::close(fd);
        }
      }
      seismo_fsync_s_ = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - startSync)
                            .count();
      std::cout << "---- Seismo fsync time   : " << seismo_fsync_s_
                << " seconds." << std::endl;
    }
  }

  float kerneltime_ms = time_point_cast<microseconds>(totalComputeTime)
                            .time_since_epoch()
                            .count();
  float outputtime_ms =
      time_point_cast<microseconds>(totalOutputTime).time_since_epoch().count();

  cout << "------------------------------------------------ " << endl;
  cout << "\n---- Elapsed Kernel Time : " << kerneltime_ms / 1E6 << " seconds."
       << endl;
  cout << "---- Elapsed Output Time : " << outputtime_ms / 1E6 << " seconds."
       << endl;
  cout << "------------------------------------------------ " << endl;
  writeMetrics(
      std::chrono::duration<double>(totalComputeTime.time_since_epoch())
          .count(),
      snapshotWriteTime, snapshotCount, snapshotBytes, seismoWriteTime,
      seismoBytes, sliceWriteTime, sliceCount, sliceBytes, sliceExtractTime,
      sliceFsyncTime);
}

// Écrit un snapshot : un fichier CSV avec la pression de tous les noeuds
std::size_t SEMproxy::saveSnapshot(int timestep, const arrayReal& field)
{
  return saveSnapshot(timestep, field, snap_folder_, snapshotSyncTime_,
                      snapshotCopyTime_);
}

// Meme ecriture, dans un dossier donne, avec ses propres compteurs (utilise
// aussi par les snapshots declenches du TP3, pour ne pas les melanger).
std::size_t SEMproxy::saveSnapshot(int timestep, const arrayReal& field,
                                   const std::string& folder, double& syncTime,
                                   double& copyTime)
{
  // quantification sur le GPU : l'hote ne lit que les donnees reduites,
  // la sonde de copie est faite dans saveSnapshotBin
  const bool encodeOnDevice = opt_.snap_format != "csv" &&
                              opt_.snap_format != "bin" &&
                              opt_.quant_where == "device";
  if (!encodeOnDevice)
  {
    // sonde (sujet) : 1re lecture du champ par le CPU = migration GPU -> hote
#ifdef USE_KOKKOS
    Kokkos::fence();
#endif
    const auto startCopy = std::chrono::steady_clock::now();
    double touch = 0.0;
    for (int n = 0; n < m_mesh->getNumberOfNodes(); n++) touch += field(n, i1);
    touchSink_ += touch;
    copyTime += std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - startCopy)
                    .count();
  }
  if (opt_.snap_format != "csv")
    return saveSnapshotBin(timestep, field, folder, syncTime, copyTime);
  std::ostringstream name;
  name << folder << "/snapshot_" << std::setw(6) << std::setfill('0')
       << timestep << ".csv";

  std::ofstream file(name.str());
  if (!file) throw std::runtime_error("Cannot open " + name.str());

  file << "x,y,z,pressure\n";
  const int nbNodes = m_mesh->getNumberOfNodes();
  for (int n = 0; n < nbNodes; n++)
  {
    file << m_mesh->nodeCoord(n, 0) << ',' << m_mesh->nodeCoord(n, 1) << ','
         << m_mesh->nodeCoord(n, 2) << ',' << field(n, i1) << '\n';
  }
  const std::size_t bytes = static_cast<std::size_t>(file.tellp());
  if (opt_.fsync_snapshots)
  {
    file.close();  // vide le tampon du programme vers le noyau
    const auto t0 = std::chrono::steady_clock::now();
    const int fd = ::open(name.str().c_str(), O_RDONLY);
    if (fd >= 0)
    {
      ::fsync(fd);  // force l'ecriture reelle sur le disque
      ::close(fd);
    }
    syncTime += std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - t0)
                    .count();
  }
  return bytes;  // octets écrits
}

std::size_t SEMproxy::saveSnapshotBin(int timestep, const arrayReal& field,
                                      const std::string& folder, double& syncTime,
                                      double& copyTime)
{
  const int nbNodes = m_mesh->getNumberOfNodes();
  const std::size_t N = static_cast<std::size_t>(nbNodes);
  std::size_t bytes = 0;

  if (snapCoordsFolders_.insert(folder).second)  // 1re fois dans ce dossier
  {
    std::vector<float> xyz(3 * N);
    for (int n = 0; n < nbNodes; n++)
      for (int d = 0; d < 3; d++)
        xyz[3 * static_cast<std::size_t>(n) + d] =
            static_cast<float>(m_mesh->nodeCoord(n, d));
    const std::string cname = folder + "/coords.bin";
    std::ofstream fc(cname, std::ios::binary);
    if (!fc) throw std::runtime_error("Cannot open " + cname);
    const field_codec::Header hc = field_codec::make_header(
        static_cast<std::uint32_t>(xyz.size()), 0, field_codec::RAW_F32, 32,
        0.f, 0.f);
    fc.write(reinterpret_cast<const char*>(&hc), sizeof(hc));
    fc.write(reinterpret_cast<const char*>(xyz.data()),
             static_cast<std::streamsize>(xyz.size() * sizeof(float)));
    bytes += static_cast<std::size_t>(fc.tellp());
    fc.close();
    if (opt_.fsync_snapshots) syncFile(cname);
  }

  const std::string& fmt = opt_.snap_format;
  field_codec::Codec codec = field_codec::RAW_F32;
  std::uint32_t nbits = 32;
  float vmin = 0.f, vmax = 0.f;
#ifdef USE_KOKKOS
  const bool onDevice = (fmt != "bin") && (opt_.quant_where == "device");
#else
  const bool onDevice = false;
#endif
  const int col = i1;

  std::vector<float> rawHost;
  std::vector<std::uint8_t> host8;
  std::vector<std::uint16_t> host16;
#ifdef USE_KOKKOS
  Kokkos::View<std::uint8_t*, MemSpace> dev8;
  Kokkos::View<std::uint16_t*, MemSpace> dev16;
#endif
  const char* payload = nullptr;
  std::size_t payloadBytes = 0;

  const auto tEnc0 = std::chrono::steady_clock::now();
  if (fmt == "bin")
  {
    rawHost.resize(N);
    for (int n = 0; n < nbNodes; n++) rawHost[n] = field(n, col);
    payload = reinterpret_cast<const char*>(rawHost.data());
    payloadBytes = N * sizeof(float);
  }
  else
  {
    std::uint32_t levels = 0;
    float scale = 0.f;
    if (fmt == "f16")
    {
      codec = field_codec::F16;
      nbits = 16;
    }
    else
    {
      codec = field_codec::QUANT;
      nbits = (fmt == "q8") ? 8u : 16u;
      const RunningStats st =
          onDevice ? computeStatsDevice(field) : computeStatsHost(field);
      vmin = static_cast<float>(st.min);
      vmax = static_cast<float>(st.max);
      levels = field_codec::quant_levels(nbits);
      scale = field_codec::quant_scale(vmin, vmax, nbits);
    }

    if (onDevice)
    {
#ifdef USE_KOKKOS
      if (nbits == 8)
      {
        dev8 = Kokkos::View<std::uint8_t*, MemSpace>(
            Kokkos::view_alloc(Kokkos::WithoutInitializing, "snap_q8"), N);
        Kokkos::parallel_for(
            "snap_q8", nbNodes,
            field_codec::QuantizeKernel<arrayReal, decltype(dev8)>{
                field, col, dev8, vmin, scale, levels});
        payload = reinterpret_cast<const char*>(dev8.data());
        payloadBytes = N;
      }
      else
      {
        dev16 = Kokkos::View<std::uint16_t*, MemSpace>(
            Kokkos::view_alloc(Kokkos::WithoutInitializing, "snap_16"), N);
        if (codec == field_codec::F16)
          Kokkos::parallel_for(
              "snap_f16", nbNodes,
              field_codec::HalfKernel<arrayReal, decltype(dev16)>{field, col,
                                                                  dev16});
        else
          Kokkos::parallel_for(
              "snap_q16", nbNodes,
              field_codec::QuantizeKernel<arrayReal, decltype(dev16)>{
                  field, col, dev16, vmin, scale, levels});
        payload = reinterpret_cast<const char*>(dev16.data());
        payloadBytes = 2 * N;
      }
      Kokkos::fence();
#endif
    }
    else
    {
#ifdef USE_KOKKOS
      Kokkos::fence();
#endif
      if (nbits == 8)
      {
        host8.resize(N);
        for (int n = 0; n < nbNodes; n++)
          host8[n] = static_cast<std::uint8_t>(
              field_codec::quantize(field(n, col), vmin, scale, levels));
        payload = reinterpret_cast<const char*>(host8.data());
        payloadBytes = N;
      }
      else
      {
        host16.resize(N);
        for (int n = 0; n < nbNodes; n++)
          host16[n] =
              (codec == field_codec::F16)
                  ? field_codec::float_to_half(field(n, col))
                  : static_cast<std::uint16_t>(field_codec::quantize(
                        field(n, col), vmin, scale, levels));
        payload = reinterpret_cast<const char*>(host16.data());
        payloadBytes = 2 * N;
      }
    }
  }
  snapshotEncodeTime_ += std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - tEnc0)
                             .count();

  if (onDevice)
  {
    const auto startCopy = std::chrono::steady_clock::now();
    double touch = 0.0;
    if (payloadBytes == N)
    {
      const std::uint8_t* p = reinterpret_cast<const std::uint8_t*>(payload);
      for (std::size_t i = 0; i < N; i++) touch += p[i];
    }
    else
    {
      const std::uint16_t* p = reinterpret_cast<const std::uint16_t*>(payload);
      for (std::size_t i = 0; i < N; i++) touch += p[i];
    }
    touchSink_ += touch;
    copyTime += std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - startCopy)
                    .count();
  }

  std::ostringstream name;
  name << folder << "/snapshot_" << std::setw(6) << std::setfill('0')
       << timestep << ".bin";
  std::ofstream file(name.str(), std::ios::binary);
  if (!file) throw std::runtime_error("Cannot open " + name.str());

  std::vector<std::uint8_t> rleBuf;
  std::uint32_t codecId = codec;
  if (opt_.snap_rle)
  {
    const auto tRle0 = std::chrono::steady_clock::now();
    field_codec::rle_encode(reinterpret_cast<const std::uint8_t*>(payload), N,
                            payloadBytes / N, rleBuf);
    snapshotRleTime_ += std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - tRle0)
                            .count();
    if (rleBuf.size() < payloadBytes)
    {
      payload = reinterpret_cast<const char*>(rleBuf.data());
      payloadBytes = rleBuf.size();
      codecId |= field_codec::RLE_FLAG;
    }
  }

  const field_codec::Header hd = field_codec::make_header(
      static_cast<std::uint32_t>(nbNodes), static_cast<std::uint32_t>(timestep),
      static_cast<field_codec::Codec>(codecId), nbits, vmin, vmax);
  file.write(reinterpret_cast<const char*>(&hd), sizeof(hd));
  file.write(payload, static_cast<std::streamsize>(payloadBytes));
  bytes += static_cast<std::size_t>(file.tellp());

  if (opt_.fsync_snapshots)
  {
    file.close();
    const auto t0 = std::chrono::steady_clock::now();
    syncFile(name.str());
    syncTime += std::chrono::duration<double>(
                    std::chrono::steady_clock::now() - t0)
                    .count();
  }
  return bytes;
}

// TP3 : pas de declenchement de chaque recepteur (-1 = jamais atteint)
void SEMproxy::writeTriggers(const std::vector<int>& triggerStep) const
{
  const std::string nom = opt_.trigger_folder + "/triggers.csv";
  std::ofstream out(nom);
  if (!out) throw std::runtime_error("Cannot open " + nom);
  out << std::setprecision(9) << "receiver,x,y,z,distance,step,t\n";
  for (int r = 0; r < nb_receivers_; r++)
  {
    const double dx = rcv_coords_[r][0] - src_coord_[0];
    const double dy = rcv_coords_[r][1] - src_coord_[1];
    const double dz = rcv_coords_[r][2] - src_coord_[2];
    out << r << ',' << rcv_coords_[r][0] << ',' << rcv_coords_[r][1] << ','
        << rcv_coords_[r][2] << ',' << std::sqrt(dx * dx + dy * dy + dz * dz)
        << ',' << triggerStep[r] << ','
        << (triggerStep[r] < 0 ? -1.0 : triggerStep[r] * dt_) << '\n';
  }
}

// Statistiques en flux du champ de pression, calculees sur l'hote (CPU).
RunningStats SEMproxy::computeStatsHost(const arrayReal& field) const
{
#ifdef USE_KOKKOS
  Kokkos::fence();  // attendre la fin des calculs avant de lire sur l'hote
#endif
  RunningStats stats;
  const int nbNodes = m_mesh->getNumberOfNodes();
  for (int n = 0; n < nbNodes; n++)
  {
    stats.add(field(n, i1));
  }

  return stats;
}

RunningStats SEMproxy::computeStatsDevice(const arrayReal& field) const
{
#ifdef USE_KOKKOS
  RunningStats result;
  Kokkos::parallel_reduce("insitu_stats", m_mesh->getNumberOfNodes(),
                          RunningStatsReducer<arrayReal>{field, i1}, result);
  return result;
#else
  return computeStatsHost(field); 
#endif
}

void SEMproxy::writeInsituStats(const std::vector<InsituRecord>& records) const
{
  std::ofstream file(opt_.insitu_file);
  if (!file) throw std::runtime_error("Cannot open " + opt_.insitu_file);
  file << std::setprecision(10);
  file << "step,t,min,max,mean,var,max_abs,energie,insitu_s\n";
  for (const auto& r : records)
  {
    file << r.step << ',' << r.time << ',' << r.stats.min << ','
         << r.stats.max << ',' << r.stats.mean << ',' << r.stats.variance()
         << ',' << r.stats.max_abs << ',' << r.stats.energy << ',' << r.seconds
         << '\n';
  }
}

// Écrit une slice : un fichier CSV avec la pression des noeuds du plan.
// Deux phases chronométrées séparément : extraction puis écriture.
std::size_t SEMproxy::saveSlice(int timestep, const arrayReal& field,
                                double& extractTime, double& writeTime,
                                double& fsyncTime)
{
  // ===== Phase 0 (une seule fois) : liste des noeuds du plan =====
  // Le parcours de tous les noeuds (cout en N^3) n'est fait qu'a la premiere
  // sortie ; ensuite on ne lit que les noeuds du plan (cout en N^2).
  if (!slice_init_done_)
  {
    const auto ti = std::chrono::steady_clock::now();
    int axis = 2;                       // 0 = x, 1 = y, 2 = z
    if (slice_axis_ == "x") axis = 0;
    if (slice_axis_ == "y") axis = 1;
    const float tol = 1e-3f;            // tolérance : 1 mm
    const int nbNodes = m_mesh->getNumberOfNodes();
    for (int n = 0; n < nbNodes; n++)
      if (std::abs(m_mesh->nodeCoord(n, axis) - slice_pos_) <= tol)
        slice_nodes_.push_back(n);
    slice_init_done_ = true;
    slice_init_s_ = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - ti).count();
  }

  // ===== Phase 1 : extraction (traitement in-situ) =====
#ifdef USE_KOKKOS
  Kokkos::fence();  // attendre que le calcul soit vraiment fini
#endif
  auto t0 = std::chrono::steady_clock::now();

  struct Point { double x, y, z, p; };  // un point de la slice
  std::vector<Point> points;            // la liste des points mis de côté
  points.reserve(slice_nodes_.size());  // une seule allocation par sortie

  for (const int n : slice_nodes_)
    points.push_back({m_mesh->nodeCoord(n, 0), m_mesh->nodeCoord(n, 1),
                      m_mesh->nodeCoord(n, 2), field(n, i1)});
  auto t1 = std::chrono::steady_clock::now();
  extractTime += std::chrono::duration<double>(t1 - t0).count();

  // Plan qui ne passe par aucun noeud (ex. --slice-pos 1005) : fichiers vides.
  // On previent une seule fois au lieu d'ecrire des slices vides en silence.
  static bool emptyWarned = false;
  if (points.empty() && !emptyWarned)
  {
    std::cerr << "---- Warning : the slice plane " << slice_axis_ << " = "
              << slice_pos_ << " m contains no mesh node, slice files will be"
              << " empty. Choose a position on a node plane." << std::endl;
    emptyWarned = true;
  }

  // ===== Phase 2 : écriture =====
  std::ostringstream name;
  name << slice_folder_ << "/slice_" << std::setw(6) << std::setfill('0')
       << timestep << ".csv";
  std::ofstream file(name.str());
  if (!file) throw std::runtime_error("Cannot open " + name.str());

  file << "x,y,z,pressure\n";
  for (const Point& pt : points)
    file << pt.x << ',' << pt.y << ',' << pt.z << ',' << pt.p << '\n';

  const std::size_t bytes = static_cast<std::size_t>(file.tellp());
  file.close();

  auto t2 = std::chrono::steady_clock::now();
  writeTime += std::chrono::duration<double>(t2 - t1).count();

  // ===== Phase 3 : fsync, seulement avec --fsync 
  if (opt_.fsync_snapshots)
  {
    syncFile(name.str());
    fsyncTime += std::chrono::duration<double>(
                     std::chrono::steady_clock::now() - t2).count();
  }

  return bytes;
}

// ===========================================================================
// Images PPM des slices (TP3, partie 1)
// ===========================================================================

// Indice de la valeur de 'sorted' la plus proche de x ('sorted' est trie).
static int nearestIndex(const std::vector<float>& sorted, float x)
{
  auto it = std::lower_bound(sorted.begin(), sorted.end(), x);
  if (it == sorted.begin()) return 0;
  if (it == sorted.end()) return static_cast<int>(sorted.size()) - 1;
  const int i = static_cast<int>(it - sorted.begin());
  return (x - sorted[i - 1] <= sorted[i] - x) ? i - 1 : i;
}

// Construit UNE FOIS la table pixel -> noeud du plan de coupe.
void SEMproxy::initSliceImage()
{
  // --- axe coupe et axes de l'image (horizontal a, vertical b) ---
  int axis = 2;
  if (slice_axis_ == "x") axis = 0;
  if (slice_axis_ == "y") axis = 1;
  const int a = (axis == 0) ? 1 : 0;
  const int b = (axis == 2) ? 1 : 2;
  const float tol = 1e-3f;  // 1 mm, comme saveSlice

  // --- 1. noeuds du plan ---
  std::vector<int> nodes;
  std::vector<float> U, V;  // coordonnees dans le plan
  const int nbNodes = m_mesh->getNumberOfNodes();
  for (int n = 0; n < nbNodes; n++)
  {
    if (std::abs(m_mesh->nodeCoord(n, axis) - slice_pos_) <= tol)
    {
      nodes.push_back(n);
      U.push_back(m_mesh->nodeCoord(n, a));
      V.push_back(m_mesh->nodeCoord(n, b));
    }
  }
  if (nodes.empty())
  {
    std::cerr << "---- Warning : no mesh node on the slice plane, images disabled."
              << std::endl;
    is_slice_image_ = false;
    return;
  }

  // --- 2. colonnes (Us) et lignes (Vs) distinctes, triees ---
  auto uniqueSorted = [tol](std::vector<float> v) {
    std::sort(v.begin(), v.end());
    std::vector<float> out;
    for (float x : v)
      if (out.empty() || x - out.back() > tol) out.push_back(x);
    return out;
  };
  const std::vector<float> Us = uniqueSorted(U);
  const std::vector<float> Vs = uniqueSorted(V);
  img_w_ = static_cast<int>(Us.size());
  img_h_ = static_cast<int>(Vs.size());

  // --- 3. chaque noeud dans sa case : grid[colonne + ligne * largeur] ---
  std::vector<int> grid(static_cast<std::size_t>(img_w_) * img_h_, -1);
  for (std::size_t k = 0; k < nodes.size(); k++)
    grid[nearestIndex(Us, U[k]) + nearestIndex(Vs, V[k]) * img_w_] = nodes[k];

  // --- 4. pixels regulierement espaces -> noeud le plus proche ---
  //        ligne 0 de l'image = haut = plus grande valeur verticale
  pix2node_.assign(grid.size(), -1);
  const float du = (img_w_ > 1) ? (Us.back() - Us.front()) / (img_w_ - 1) : 0.f;
  const float dv = (img_h_ > 1) ? (Vs.back() - Vs.front()) / (img_h_ - 1) : 0.f;
  for (int y = 0; y < img_h_; y++)
  {
    const int iv = nearestIndex(Vs, Vs.back() - y * dv);
    for (int x = 0; x < img_w_; x++)
    {
      const int iu = nearestIndex(Us, Us.front() + x * du);
      const int node = grid[iu + iv * img_w_];
      if (node < 0) throw std::runtime_error("initSliceImage : grille incomplete");
      pix2node_[x + static_cast<std::size_t>(y) * img_w_] = node;
    }
  }
  std::cout << "---- Slice image : " << img_w_ << " x " << img_h_ << " pixels ("
            << nodes.size() << " nodes on the plane)." << std::endl;
}

// Ecrit une image PPM de la slice (version CPU : le champ est lu par l'hote).
std::size_t SEMproxy::saveSliceImage(int timestep, const arrayReal& field)
{
  // --- 0. premiere fois : construire la table pixel -> noeud ---
  if (pix2node_.empty())
  {
    const auto t = std::chrono::steady_clock::now();
    initSliceImage();
#ifdef USE_KOKKOS
    // mode device : copier la table sur le GPU et reserver la place de l'image
    if (is_slice_image_ && opt_.image_mode == "device")
    {
      const int np = static_cast<int>(pix2node_.size());
      pix2nodeD_ = Kokkos::View<int*>("pix2nodeD", np);
      imgD_ = Kokkos::View<unsigned char*>("imgD", 3 * np);
      Kokkos::View<const int*, Kokkos::HostSpace,
                   Kokkos::MemoryTraits<Kokkos::Unmanaged>>
          tableCPU(pix2node_.data(), np);
      Kokkos::deep_copy(pix2nodeD_, tableCPU);
    }
#endif
    image_init_s_ += std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - t).count();
    if (!is_slice_image_) return 0;  // aucun noeud sur le plan
  }

  // --- 1. lecture du champ + max de |p| ---
#ifdef USE_KOKKOS
  Kokkos::fence();  // annexe 1 : le calcul du pas est fini
#endif
  const auto t0 = std::chrono::steady_clock::now();

  const std::size_t np = pix2node_.size();
  const bool onDevice = (opt_.image_mode == "device");
  std::vector<float> vals;  // pressions lues par le CPU (mode host)
  float localMax = 0.f;

  if (!onDevice)
  {
    // CPU : le CPU lit les pressions du plan dans pnGlobal
    vals.resize(np);
    for (std::size_t k = 0; k < np; k++)
    {
      vals[k] = field(pix2node_[k], i1);
      localMax = std::max(localMax, std::abs(vals[k]));
    }
  }
  else
  {
#ifdef USE_KOKKOS
    // GPU : chaque fil lit un pixel, on garde le plus grand |p|
    const auto tab = pix2nodeD_;
    const auto f = field;
    const int col = i1;
    Kokkos::parallel_reduce(
        "imageMax", static_cast<int>(np),
        KOKKOS_LAMBDA(const int k, float& m) {
          const float p = f(tab(k), col);
          const float a = (p < 0.f) ? -p : p;
          if (a > m) m = a;
        },
        Kokkos::Max<float>(localMax));
#else
    throw std::runtime_error("--image-mode device needs a Kokkos build");
#endif
  }

  // --- 2. borne : bornes symetriques [-bound, bound], 0 au centre ---
  float bound = localMax;  // local
  if (opt_.image_norm == "running")
  {
    img_running_max_ = std::max(img_running_max_, localMax);
    bound = img_running_max_;
  }
  else if (opt_.image_norm == "fixed")
    bound = opt_.image_bound;

  // --- 3. couleurs ---
  std::vector<ppm::RGB> pixels(np);
  if (!onDevice)
  {
    for (std::size_t k = 0; k < np; k++)
      pixels[k] = ppm::coolwarm(ppm::normalize_symmetric(vals[k], bound));
  }
#ifdef USE_KOKKOS
  else
  {
    // GPU : 1 fil = 1 pixel, il ecrit ses 3 octets (R, G, B) dans imgD_
    const auto tab = pix2nodeD_;
    const auto img = imgD_;
    const auto f = field;
    const int col = i1;
    const float b = bound;
    Kokkos::parallel_for(
        "imageColors", static_cast<int>(np), KOKKOS_LAMBDA(const int k) {
          const ppm::RGB c =
              ppm::coolwarm(ppm::normalize_symmetric(f(tab(k), col), b));
          img(3 * k) = c.r;
          img(3 * k + 1) = c.g;
          img(3 * k + 2) = c.b;
        });
    Kokkos::fence();  // annexe 1 : couleurs vraiment finies
  }
#endif

  const auto t1 = std::chrono::steady_clock::now();
  image_extract_s_ += std::chrono::duration<double>(t1 - t0).count();

  // --- 3 bis. transfert de l'image GPU -> CPU (mode device) ---
#ifdef USE_KOKKOS
  if (onDevice)
  {
    static_assert(sizeof(ppm::RGB) == 3, "RGB doit faire 3 octets");
    Kokkos::View<unsigned char*, Kokkos::HostSpace,
                 Kokkos::MemoryTraits<Kokkos::Unmanaged>>
        imgCPU(reinterpret_cast<unsigned char*>(pixels.data()), 3 * np);
    Kokkos::deep_copy(imgCPU, imgD_);
    image_copy_s_ += std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - t1).count();
  }
#endif

  // --- 4. ecriture ---
  const auto tw = std::chrono::steady_clock::now();
  std::ostringstream name;
  name << opt_.image_folder << "/slice_" << std::setw(6) << std::setfill('0')
       << timestep << ".ppm";
  const std::size_t bytes = ppm::write_ppm(name.str(), pixels, img_w_, img_h_,
                                           opt_.image_format == "p6");
  const auto t2 = std::chrono::steady_clock::now();
  image_write_s_ += std::chrono::duration<double>(t2 - tw).count();
  
  // --- 5. fsync : seulement avec --fsync
  if (opt_.fsync_snapshots)
  {
    syncFile(name.str());
    image_fsync_s_ += std::chrono::duration<double>(
                          std::chrono::steady_clock::now() - t2).count();
  }
 
  image_count_++;
  return bytes;
}

// Ajoute une ligne dans le fichier de métriques (crée l'en-tête si besoin)
void SEMproxy::writeMetrics(double computeTime, double snapshotWriteTime,
                            int snapshotCount, std::size_t snapshotBytes,
                            double seismoWriteTime,
                            std::size_t seismoBytes,
                            double sliceWriteTime, int sliceCount,
                            std::size_t sliceBytes, double sliceExtractTime,
                            double sliceFsyncTime) const
{
  if (opt_.metrics_file.empty()) return;

  struct rusage usage;
  getrusage(RUSAGE_SELF, &usage);

  int threads = 1;
#ifdef USE_KOKKOS
  threads = Kokkos::DefaultExecutionSpace().concurrency();
#endif

  const bool newFile = !std::filesystem::exists(opt_.metrics_file) ||
                       std::filesystem::file_size(opt_.metrics_file) == 0;
  std::ofstream file(opt_.metrics_file, std::ios::app);
  if (!file) throw std::runtime_error("Cannot open " + opt_.metrics_file);

  if (newFile)
  {
    file << "ex,ey,ez,order,nb_nodes,nb_elements,dt,timemax,nb_steps,threads,"
            "snapshots,snap_interval,compute_time_s,snapshot_write_time_s,"
            "snapshot_count,snapshot_bytes,max_rss_kb,nb_receivers,"
            "seismo_write_time_s,seismo_bytes,"
            "insitu_sismos,insitu_sismos_loop_s,insitu_sismos_final_s,"
            "seismo_fsync_time_s,"
            "slices,slice_axis,slice_pos,slice_write_time_s,"
            "slice_count,slice_bytes,slice_extract_time_s,slice_fsync_time_s,"
            "fsync,snapshot_sync_time_s,insitu_stats_s,insitu_hist_s,"
            "insitu_vel_s,insitu_write_s,seismo_extract_time_s,"
            "snapshot_copy_s,insitu_copy_s,snap_format,snap_encode_s,snap_rle,snap_rle_s,"
            "trigger_threshold,trigger_count,trigger_bytes,trigger_write_time_s,"
            "trigger_copy_s,trigger_sync_time_s,trigger_check_time_s,"
            "stop_after_receivers,stop_threshold,stop_reason,stop_step,"
            "planned_steps,stop_check_time_s,"
            "slice_image,image_format,image_norm,image_width,image_height,"
            "image_init_s,image_extract_s,image_write_s,image_fsync_s,"
            "image_count,image_bytes,image_mode,image_copy_s,total_time_s,threshold_dref,"
            "slice_init_s,vel_fit_s,vel_fit_m_s\n";
  }
  file << std::setprecision(9) << opt_.ex << ',' << opt_.ey << ',' << opt_.ez
       << ',' << opt_.order << ',' << m_mesh->getNumberOfNodes() << ','
       << m_mesh->getNumberOfElements() << ',' << dt_ << ',' << timemax_ << ','
       << num_sample_ << ',' << threads << ',' << (is_snapshots_ ? 1 : 0)
       << ',' << snap_time_interval_ << ',' << computeTime << ','
       << snapshotWriteTime << ',' << snapshotCount << ',' << snapshotBytes
       << ',' << usage.ru_maxrss << ','
       << (opt_.no_seismos ? 0 : nb_receivers_)  // --no-seismos : aucun recepteur utilise
       << ','
       << seismoWriteTime << ',' << seismoBytes << ','
       << (opt_.insitu_sismos ? 1 : 0) << ',' << insitu_sismos_loop_s_ << ','
       << insitu_sismos_final_s_ << ',' << seismo_fsync_s_ << ','
       << (is_slices_ ? 1 : 0) << ',' << slice_axis_ << ',' << slice_pos_
       << ',' << sliceWriteTime << ',' << sliceCount << ',' << sliceBytes
       << ',' << sliceExtractTime << ',' << sliceFsyncTime << ','
       << (opt_.fsync_snapshots ? 1 : 0) << ',' << snapshotSyncTime_ << ','
       << insitu_stats_s_ << ',' << insitu_hist_s_ << ',' << insitu_vel_s_
       << ',' << insitu_write_s_ << ',' << seismo_extract_s_ << ',' << snapshotCopyTime_ << ',' << insitu_copy_s_ << ',' << opt_.snap_format
       << ',' << snapshotEncodeTime_ << ',' << (opt_.snap_rle ? 1 : 0)
       << ',' << snapshotRleTime_ << ','
       << opt_.trigger_threshold << ',' << trigger_count_ << ','
       << trigger_bytes_ << ',' << trigger_write_s_ << ',' << trigger_copy_s_
       << ',' << trigger_sync_s_ << ',' << trigger_check_s_ << ','
       << opt_.stop_after_receivers << ',' << opt_.stop_threshold << ','
       << stop_reason_ << ',' << stop_step_ << ',' << planned_steps_ << ','
       << stop_check_s_ << ','
       << (is_slice_image_ ? 1 : 0) << ',' << opt_.image_format << ','
       << opt_.image_norm << ',' << img_w_ << ',' << img_h_ << ','
       << image_init_s_ << ',' << image_extract_s_ << ',' << image_write_s_
       << ',' << image_fsync_s_ << ',' << image_count_ << ',' << image_bytes_
       << ',' << opt_.image_mode << ',' << image_copy_s_ << ','
       << std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                        kProgramStart)
              .count()
       << ',' << opt_.threshold_dref << ',' << slice_init_s_ << ','
       << vel_fit_s_ << ',' << vel_fit_m_s_ << '\n';
}

// Initialize arrays
void SEMproxy::init_arrays()
{
  cout << "Allocate host memory for source and pressure values ..." << endl;

  rhsElement = allocateVector<vectorInt>(myNumberOfRHS, "rhsElement");
  rhsWeights = allocateArray2D<arrayReal>(
      myNumberOfRHS, m_mesh->getNumberOfPointsPerElement(), "RHSWeight");
  myRHSTerm = allocateArray2D<arrayReal>(myNumberOfRHS, num_sample_, "RHSTerm");
  pnGlobal =
      allocateArray2D<arrayReal>(m_mesh->getNumberOfNodes(), 2, "pnGlobal");
  pnAtReceiver =
      allocateArray2D<arrayReal>(nb_receivers_, num_sample_, "pnAtReceiver");
  // Receiver
  rhsElementRcv = allocateVector<vectorInt>(nb_receivers_, "rhsElementRcv");
  rhsWeightsRcv = allocateArray2D<arrayReal>(
      nb_receivers_, m_mesh->getNumberOfPointsPerElement(), "RHSWeightRcv");
}

// Initialize sources
void SEMproxy::init_source()
{
  arrayReal myRHSLocation = allocateArray2D<arrayReal>(1, 3, "RHSLocation");
  // std::cout << "All source are currently are coded on element 50." <<
  // std::endl;
  std::cout << "All source are currently are coded on middle element."
            << std::endl;
  int ex = nb_elements_[0];
  int ey = nb_elements_[1];
  int ez = nb_elements_[2];

  int lx = domain_size_[0];
  int ly = domain_size_[1];
  int lz = domain_size_[2];

  // Get source element index

  int source_index = cellIndex(src_coord_[0], ex, lx) +
                     cellIndex(src_coord_[1], ey, ly) * ex +
                     cellIndex(src_coord_[2], ez, lz) * ey * ex;

  for (int i = 0; i < 1; i++)
  {
    rhsElement[i] = source_index;
  }

  // Get coordinates of the corners of the sourc element
  float cornerCoords[8][3];
  int I = 0;
  int nodes_corner[2] = {0, m_mesh->getOrder()};
  for (int k : nodes_corner)
  {
    for (int j : nodes_corner)
    {
      for (int i : nodes_corner)
      {
        int nodeIdx = m_mesh->globalNodeIndex(rhsElement[0], i, j, k);
        cornerCoords[I][0] = m_mesh->nodeCoord(nodeIdx, 0);
        cornerCoords[I][2] = m_mesh->nodeCoord(nodeIdx, 2);
        cornerCoords[I][1] = m_mesh->nodeCoord(nodeIdx, 1);
        I++;
      }
    }
  }

  // initialize source term
  vector<float> sourceTerm =
      myUtils.computeSourceTerm(num_sample_, dt_, f0, sourceOrder);
  for (int j = 0; j < num_sample_; j++)
  {
    myRHSTerm(0, j) = sourceTerm[j];
    if (j % 100 == 0)
      cout << "Sample " << j << "\t: sourceTerm = " << sourceTerm[j] << endl;
  }

  // get element number of source term
  myElementSource = rhsElement[0];
  cout << "Element number for the source location: " << myElementSource << endl
       << endl;

  int order = m_mesh->getOrder();

  switch (order)
  {
    case 1:
      SourceAndReceiverUtils::ComputeRHSWeights<1>(cornerCoords, src_coord_,
                                                   rhsWeights);
      break;
    case 2:
      SourceAndReceiverUtils::ComputeRHSWeights<2>(cornerCoords, src_coord_,
                                                   rhsWeights);
      break;
    case 3:
      SourceAndReceiverUtils::ComputeRHSWeights<3>(cornerCoords, src_coord_,
                                                   rhsWeights);
      break;
    default:
      throw std::runtime_error("Unsupported order: " + std::to_string(order));
  }

  // Receivers computation
  for (int r = 0; r < nb_receivers_; r++)
  {
    const std::array<float, 3>& rc = rcv_coords_[r];

    int receiver_index = cellIndex(rc[0], ex, lx) +
                         cellIndex(rc[1], ey, ly) * ex +
                         cellIndex(rc[2], ez, lz) * ey * ex;
    rhsElementRcv[r] = receiver_index;

    float cornerCoordsRcv[8][3];
    int Ir = 0;
    for (int k : nodes_corner)
      for (int j : nodes_corner)
        for (int i : nodes_corner)
        {
          int nodeIdx = m_mesh->globalNodeIndex(rhsElementRcv[r], i, j, k);
          cornerCoordsRcv[Ir][0] = m_mesh->nodeCoord(nodeIdx, 0);
          cornerCoordsRcv[Ir][1] = m_mesh->nodeCoord(nodeIdx, 1);
          cornerCoordsRcv[Ir][2] = m_mesh->nodeCoord(nodeIdx, 2);
          Ir++;
        }

    switch (order)
    {
      case 1:
        SourceAndReceiverUtils::ComputeRHSWeights<1>(cornerCoordsRcv, rc,
                                                     rhsWeightsRcv, r);
        break;
      case 2:
        SourceAndReceiverUtils::ComputeRHSWeights<2>(cornerCoordsRcv, rc,
                                                     rhsWeightsRcv, r);
        break;
      case 3:
        SourceAndReceiverUtils::ComputeRHSWeights<3>(cornerCoordsRcv, rc,
                                                     rhsWeightsRcv, r);
        break;
      default:
        throw std::runtime_error("Unsupported order: " + std::to_string(order));
    }
  }
}

// Ecrit les stats in-situ des sismos : memes colonnes que analysis/sismos_adhoc.py
void SEMproxy::writeInsituSismos(const std::vector<SeismoStream>& streams,
                                 const std::vector<SeismoFinal>& finals,
                                 const std::array<double, 2>& velPeak,
                                 const std::array<double, 2>& velFirst) const
{
  // cree le dossier du fichier s'il n'existe pas encore (ex. le dossier des sismos)
  const auto dossier = std::filesystem::path(opt_.insitu_sismos_file).parent_path();
  if (!dossier.empty()) std::filesystem::create_directories(dossier);

  std::ofstream out(opt_.insitu_sismos_file);
  if (!out) throw std::runtime_error("Cannot open " + opt_.insitu_sismos_file);
  out << std::setprecision(9);
  out << "receiver,x,y,z,min,max,mean,var,energy,t_peak,t_first,f_dom,"
         "f_dom_direct\n";
  for (int r = 0; r < nb_receivers_; r++)
  {
    const RunningStats& s = streams[r].stats;
    out << r << ',' << rcv_coords_[r][0] << ',' << rcv_coords_[r][1] << ','
        << rcv_coords_[r][2] << ',' << s.min << ',' << s.max << ',' << s.mean
        << ',' << s.variance() << ',' << s.energy * dt_ << ','
        << streams[r].t_peak << ',' << finals[r].t_first << ','
        << finals[r].f_dom << ',' << finals[r].f_dom_direct << '\n';
  }

  // vitesse : fichier a cote, meme format que velocity_sismos.csv (ad-hoc)
  const std::string fv =
      (dossier.empty() ? std::string("") : dossier.string() + "/") +
      "insitu_velocity_sismos.csv";
  std::ofstream vel(fv);
  if (!vel) throw std::runtime_error("Cannot open " + fv);
  vel << std::setprecision(6) << "method,velocity,t0\n"
      << "t_peak," << velPeak[0] << ',' << velPeak[1] << '\n'
      << "t_first," << velFirst[0] << ',' << velFirst[1] << '\n';
}

void SEMproxy::saveSeismos()
{
  std::filesystem::create_directories(seismo_dir_);

  // positions des recepteurs (utile pour la visualisation)
  std::ofstream pos(seismo_dir_ + "/receivers.csv");
  pos << "id,x,y,z\n";
  for (int r = 0; r < nb_receivers_; r++)
    pos << r << "," << rcv_coords_[r][0] << "," << rcv_coords_[r][1] << ","
        << rcv_coords_[r][2] << "\n";

  // sismos : une colonne par recepteur
  std::ofstream out(seismo_dir_ + "/seismos.csv");
  out << std::setprecision(9);
  out << "time";
  for (int r = 0; r < nb_receivers_; r++) out << ",rcv" << r;
  out << "\n";
  for (int t = 0; t < num_sample_; t++)
  {
    out << t * dt_;
    for (int r = 0; r < nb_receivers_; r++) out << "," << pnAtReceiver(r, t);
    out << "\n";
  }
}

void SEMproxy::readReceivers(const std::string& filename,
                             const SemProxyOptions& opt)
{
  rcv_coords_.clear();

  if (filename.empty())  // comportement historique : 1 recepteur
  {
    rcv_coords_.push_back({opt.rcvx, opt.rcvy, opt.rcvz});
  }
  else
  {
    std::ifstream in(filename);
    if (!in)
      throw std::runtime_error("Cannot open receivers file: " + filename);

    std::string line;
    while (std::getline(in, line))
    {
      if (line.empty() || line[0] == '#') continue;
      std::replace(line.begin(), line.end(), ',', ' ');
      std::istringstream ss(line);
      std::array<float, 3> c;
      if (ss >> c[0] >> c[1] >> c[2])  // l'en-tete x,y,z echoue ici : ignore
        rcv_coords_.push_back(c);
    }
    if (rcv_coords_.empty())
      throw std::runtime_error("No receiver found in " + filename);
  }

  const float L[3] = {opt.lx, opt.ly, opt.lz};
  for (size_t r = 0; r < rcv_coords_.size(); r++)
    for (int d = 0; d < 3; d++)
      if (rcv_coords_[r][d] < 0 || rcv_coords_[r][d] > L[d])
        throw std::runtime_error("Receiver " + std::to_string(r) +
                                 " is outside the domain");

  nb_receivers_ = rcv_coords_.size();
  std::cout << "Receivers loaded: " << nb_receivers_ << std::endl;
}

SolverFactory::implemType SEMproxy::getImplem(string implemArg)
{
  if (implemArg == "makutu") return SolverFactory::MAKUTU;
  if (implemArg == "shiva") return SolverFactory::SHIVA;

  throw std::invalid_argument(
      "Implentation type does not follow any valid type.");
}

SolverFactory::meshType SEMproxy::getMesh(string meshArg)
{
  if (meshArg == "cartesian") return SolverFactory::Struct;
  if (meshArg == "ucartesian") return SolverFactory::Unstruct;

  std::cout << "Mesh type found is " << meshArg << std::endl;
  throw std::invalid_argument("Mesh type does not follow any valid type.");
}

SolverFactory::methodType SEMproxy::getMethod(string methodArg)
{
  if (methodArg == "sem") return SolverFactory::SEM;
  if (methodArg == "dg") return SolverFactory::DG;

  throw std::invalid_argument("Method type does not follow any valid type.");
}

float SEMproxy::find_cfl_dt(float cfl_factor)
{
  float sqrtDim3 = 1.73;  // to change for 2d
  float min_spacing = m_mesh->getMinSpacing();
  float v_max = m_mesh->getMaxSpeed();

  float dt = cfl_factor * min_spacing / (sqrtDim3 * v_max);

  return dt;
}
