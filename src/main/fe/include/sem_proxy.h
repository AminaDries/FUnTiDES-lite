//************************************************************************
//   proxy application v.0.0.1
//
//  semproxy.hpp: the main interface of SEM proxy application
//
//************************************************************************

#ifndef SEMPROXY_HPP_
#define SEMPROXY_HPP_

#include <data_type.h>
#include <model_struct.h>
#include <model_unstruct.h>
#include <solver_factory.h>
#include <utils.h>

#include <array>
#include <memory>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include <cstddef>
#include "insitu_stats.h" 
#include "insitu_sismos.h"
#include "sem_proxy_options.h"

struct InsituRecord                                               
{                                                                  
  int step;                            
  double time;                              
  RunningStats stats;        
  double seconds;      
};  

/**
 * @class SEMproxy
 */

class SEMproxy
{
 public:
  /**
   * @brief Constructor of the SEMproxy class
   */
  SEMproxy(const SemProxyOptions& cfg);

  /**
   * @brief Destructor of the SEMproxy class
   */
  ~SEMproxy(){};

  /**
   * @brief Initialize the simulation.
   * @post run()
   */
  void initFiniteElem()
  {
    init_arrays();
    init_source();
  };

  /**
   * @brief Run the simulation.
   * @pre This must be called after init()
   * @post Optional printout performance resutls
   */
  void run();

  /**
   * @brief Computes optimal time step using CFL stability condition for seismic
   * wave propagation
   *
   * Calculates the maximum stable time step for explicit finite difference
   * schemes using the CFL condition: dt ≤ CFL_factor × min_spacing / (√D ×
   * v_max) where D is the number of dimension.
   *
   * @param cfl_factor Stability factor (0.5-0.7 for 2nd-order, 0.3-0.4 for
   * higher-order schemes)
   * @return dt the max timestep.
   *
   * @note Typical values: 0.5-0.7 for 2nd-order, 0.3-0.4 for higher-order
   * schemes
   * @warning Must be called before time-stepping loop to ensure numerical
   * stability
   *
   */
  float find_cfl_dt(float cfl_factor);

  //void saveSnapshot(int timestep)
  // :: void saveSnapshot(int timestep, const arrayReal& field);
  
  std::size_t saveSnapshot(int timestep, const arrayReal& field);
  // meme ecriture, dans un dossier donne, avec ses propres compteurs
  // (copie GPU->hote et fsync) : sert aussi aux snapshots declenches du TP3
  std::size_t saveSnapshot(int timestep, const arrayReal& field,
                           const std::string& folder, double& syncTime,
                           double& copyTime);
  void writeTriggers(const std::vector<int>& triggerStep) const;
  std::size_t saveSnapshotBin(int timestep, const arrayReal& field,
                              const std::string& folder, double& syncTime,
                              double& copyTime);
  std::size_t saveSlice(int timestep, const arrayReal& field,
                        double& extractTime, double& writeTime,
                        double& fsyncTime);
  void initSliceImage();                      // table pixel -> noeud (une fois)
  std::size_t saveSliceImage(int timestep, const arrayReal& field);
  void writeMetrics(double computeTime, double snapshotWriteTime,
                    int snapshotCount, std::size_t snapshotBytes,
                    double seismoWriteTime, std::size_t seismoBytes,
                    double sliceWriteTime, int sliceCount,
                    std::size_t sliceBytes, double sliceExtractTime,
                    double sliceFsyncTime) const;
      RunningStats computeStatsHost(const arrayReal& field) const;
      RunningStats computeStatsDevice(const arrayReal& field) const;
      void writeInsituStats(const std::vector<InsituRecord>& records) const;
      void writeInsituSismos(const std::vector<SeismoStream>& streams,
                             const std::vector<SeismoFinal>& finals,
                             const std::array<double, 2>& velPeak,
                             const std::array<double, 2>& velFirst) const;

  private:
  int i1 = 0;
  int i2 = 1;
  double snapshotSyncTime_ = 0.0;  // secondes passees dans fsync (snapshots)

  // proper to cartesian mesh
  // or any structured mesh
  int nb_elements_[3] = {0};
  int nb_nodes_[3] = {0};
  std::array<float, 3> src_coord_ = {0};
  float domain_size_[3] = {0};
  std::vector<std::array<float, 3>> rcv_coords_;
  int nb_receivers_ = 1;
  double insitu_sismos_loop_s_ = 0.0;   // temps in-situ sismos dans la boucle
  double insitu_sismos_final_s_ = 0.0;  // temps in-situ sismos en fin de simulation
  double seismo_fsync_s_ = 0.0;         // temps du fsync de seismos.csv
  double seismo_extract_s_ = 0.0;       // temps d'extraction des recepteurs (tous les pas)
  // TP3 : snapshots declenches par l'arrivee de l'onde aux recepteurs
  int trigger_count_ = 0;                // nombre de snapshots declenches
  std::size_t trigger_bytes_ = 0;        // volume ecrit
  double trigger_write_s_ = 0.0;         // temps total d'ecriture (copie et fsync compris)
  double trigger_copy_s_ = 0.0;          // dont copie GPU -> hote (sonde)
  double trigger_sync_s_ = 0.0;          // dont fsync
  double trigger_check_s_ = 0.0;         // temps du test de declenchement
  // TP3 : arret anticipe
  int planned_steps_ = 0;                // pas prevus (timemax / dt)
  int stop_step_ = -1;                   // dernier pas calcule si arret anticipe
  std::string stop_reason_ = "none";     // none | receivers
  double stop_check_s_ = 0.0;            // temps du test d'arret
  double insitu_stats_s_ = 0.0;  // temps in-situ stats (boucle)
  double insitu_hist_s_ = 0.0;   // temps in-situ histogramme (boucle)
  double insitu_vel_s_ = 0.0;    // temps in-situ pics par noeud (boucle)
  double vel_fit_s_ = 0.0;       // regression de la vitesse en fin de simulation
  double vel_fit_m_s_ = 0.0;     // vitesse du front estimee in situ (m/s)
  double insitu_write_s_ = 0.0;  // ecriture (+ fsync) des fichiers in-situ
  double snapshotCopyTime_ = 0.0;  // sonde : 1re lecture du champ par le CPU (snapshots)
  double insitu_copy_s_ = 0.0;     // sonde : idem pour les stats in-situ en mode host
  std::set<std::string> snapCoordsFolders_;  // dossiers ou coords.bin est deja ecrit
  double snapshotEncodeTime_ = 0.0;
  double snapshotRleTime_ = 0.0;
  double touchSink_ = 0.0;         // empeche le compilateur de supprimer la boucle de sonde
  std::string seismo_dir_;

  SemProxyOptions opt_;
  
  // snapshots
  bool is_snapshots_;
  int snap_time_interval_;
  std::string snap_folder_;

  // slices
  bool is_slices_;
  std::string slice_axis_;
  float slice_pos_;
  std::string slice_folder_;
    std::vector<int> slice_nodes_;       
  bool slice_init_done_ = false;       
  double slice_init_s_ = 0.0;          

  
  // images PPM des slices (TP3, partie 1)
  bool is_slice_image_ = false;
  int img_w_ = 0, img_h_ = 0;          // taille de l'image en pixels
  std::vector<int> pix2node_;          // pour chaque pixel : numero du noeud
  float img_running_max_ = 0.f;        // max |p| vu jusqu'ici (norm running)
  double image_init_s_ = 0.0;          // temps de construction de la table
  double image_extract_s_ = 0.0;       // temps lecture du champ + couleurs
  double image_write_s_ = 0.0;         // temps d'ecriture PPM
  double image_fsync_s_ = 0.0;         // temps du fsync
  int image_count_ = 0;                // nombre d'images ecrites
  std::size_t image_bytes_ = 0;        // octets ecrits au total
  double image_copy_s_ = 0.0;          // transfert image GPU -> CPU (mode device)
#ifdef USE_KOKKOS
  Kokkos::View<int*> pix2nodeD_;       // table pixel -> noeud, en memoire GPU
  Kokkos::View<unsigned char*> imgD_;  // image (3 octets par pixel), en memoire GPU
#endif

  // physics
  bool isElastic_;

  // time parameters
  float dt_;
  float timemax_;
  int num_sample_;
  // source parameters
  const int myNumberOfRHS = 1;
  const float f0 = 5.;
  const int sourceOrder = 2;
  int myElementSource = 0;

  std::shared_ptr<model::ModelApi<float, int>> m_mesh;
  std::unique_ptr<SEMSolverBase> m_solver;
  SolverUtils myUtils;

  // arrays
  arrayReal myRHSTerm;
  arrayReal pnGlobal;
  vectorInt rhsElement;
  vectorInt rhsElementRcv;
  arrayReal rhsWeights;
  arrayReal rhsWeightsRcv;
  arrayReal pnAtReceiver;

  // initialize source and RHS
  void init_source();

  void readReceivers(const std::string& filename, const SemProxyOptions& opt);

  void saveSeismos();

  // allocate arrays and vectors
  void init_arrays();

  // private methods to pars argv options
  int getPhysic(string physicArg);
  SolverFactory::implemType getImplem(string implemArg);
  SolverFactory::methodType getMethod(string methodArg);
  SolverFactory::meshType getMesh(string meshArg);
};

#endif /* SEMPROXY_HPP_ */
